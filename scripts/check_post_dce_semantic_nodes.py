"""Native F32 boundaries, identity lifecycle and observable-value regression."""

import argparse
import csv
import hashlib
import io
import json
from pathlib import Path
import random
import resource
import subprocess


STAGES = ("RemoveDeadNodes0", "ExprOpt", "UsedBits", "SplitNodes", "RemoveDeadNodes1")


def table(path):
    lines = path.read_text().splitlines()
    assert lines[0].startswith("#meta\t") and lines[-1].startswith("#footer\t"), path
    meta, footer = json.loads(lines[0][6:]), json.loads(lines[-1][8:])
    rows = list(csv.DictReader(io.StringIO("\n".join(lines[1:-1])), delimiter="\t"))
    assert footer["complete"] and footer["rowCount"] == len(rows), path
    return meta, rows


def run(binary, fixture, work, name, flags, succeeds=True):
    destination = work / name
    destination.mkdir(parents=True, exist_ok=True)
    command = [str(binary), f"--dir={destination}", *flags, str(fixture)]
    with (destination / "driver.log").open("w") as output:
        result = subprocess.run(command, stdout=output, stderr=subprocess.STDOUT, check=False)
    assert (result.returncode == 0) == succeeds, (command, result.returncode, destination)
    return destination


def evaluate(graph, a, b, state):
    nodes = {node["name"]: node for node in graph["nodes"]}
    known = {}
    for name, node in nodes.items():
        leaf = node["nodePath"][-1]
        if node["type"] == "NODE_INP":
            known[name] = {"a": a, "b": b, "clock": 1}[leaf]
        elif node["type"] == "NODE_REG_SRC":
            known[name] = state
    # Producer geometry is independent of the expression evaluator.
    for node in nodes.values():
        if node["type"] == "NODE_REG_SRC" and "$" in node["nodePath"][-1]:
            high, low = map(int, node["nodePath"][-1].rsplit("$", 1)[1].split("_"))
            known[node["name"]] = (state >> low) & ((1 << (high - low + 1)) - 1)

    def value(name):
        if name in known:
            return known[name]
        node = nodes[name]
        assert len(node["assignTrees"]) == 1, name
        tree = node["assignTrees"][0]
        expressions = {expression["id"]: expression for expression in tree["nodes"]}

        def expression(index):
            item = expressions[index]
            children = item["children"]
            arguments = [expression(child) for child in children]
            operation = item["op"]
            if "node" in item:
                result = value(item["node"])
            elif operation == "OP_INT":
                result = int(item["strVal"])
            elif operation == "OP_XOR":
                result = arguments[0] ^ arguments[1]
            elif operation == "OP_OR":
                result = arguments[0] | arguments[1]
            elif operation == "OP_AND":
                result = arguments[0] & arguments[1]
            elif operation == "OP_EQ":
                result = int(arguments[0] == arguments[1])
            elif operation == "OP_MUX":
                result = arguments[1] if arguments[0] else arguments[2]
            elif operation == "OP_CAT":
                result = (arguments[0] << expressions[children[1]]["width"]) | arguments[1]
            elif operation == "OP_BITS":
                result = arguments[0] >> item["values"][1]
            elif operation == "OP_BITS_NOSHIFT":
                high, low = item["values"]
                result = arguments[0] & (((1 << (high - low + 1)) - 1) << low)
            elif operation in ("OP_PAD", "OP_ASUINT", "OP_ASSINT"):
                result = arguments[0]
            elif operation == "OP_SHL":
                result = arguments[0] << item["values"][0]
            elif operation == "OP_SHR":
                result = arguments[0] >> item["values"][0]
            else:
                raise AssertionError((name, operation))
            return result & ((1 << item["width"]) - 1)

        result = expression(tree["root"]) & ((1 << node["width"]) - 1)
        known[name] = result
        return result

    return {node["nodePath"][-1]: value(name) for name, node in nodes.items() if node["type"] == "NODE_OUT"}


def check_partial_assignment_dump(path):
    graph = json.loads(path.read_text())
    assert graph["nodeStructureSchema"] == "gsim.node-structure.v1"
    assert graph["nodeStructureComplete"] and graph["assignmentOrder"] == "native-vector-order"
    inventory = {node["name"]: node for node in [*graph["nodes"], *graph["memories"]]}
    slots = ("assignTrees", "valTree", "resetTree", "resetCond", "resetVal", "memTree")
    for item in inventory.values():
        assert all(slot in item for slot in slots), item["name"]
        trees = [*item["assignTrees"], *(item[slot] for slot in slots[1:])]
        for tree in trees:
            if tree is None:
                continue
            for expression in tree["nodes"]:
                assert all(key in expression for key in (
                    "nativeId", "opcode", "op", "width", "sign", "isClock", "reset", "usedBit",
                    "nodeId", "memoryNodeId", "values", "strVal", "children")), expression
    state, clock = inventory["state"], inventory["c0"]
    assert clock["isClock"] and state["clockId"] == clock["id"]
    assert state["width"] == 9 and state["sign"] == 1 and state["usedBit"] == 5
    assert state["order"] == 37 and state["orderInSuper"] == 3
    assert state["reset"] == 1 and state["asReset"] == 3 and not state["regSplit"]
    assert state["regNextId"] == inventory["stateNext"]["id"]
    assert len(state["assignTrees"]) == 2 and state["assignTrees"][1] is None
    assert all(state[key] is not None for key in ("valTree", "resetTree", "resetCond", "resetVal"))
    literal = next(expression for expression in state["resetVal"]["nodes"] if expression["op"] == "OP_INT")
    assert literal["strVal"] == "h1xz" and literal["width"] == 9 and literal["sign"] == 1
    assert literal["usedBit"] == 7 and literal["values"] == [9, 4]
    memory = inventory["storage"]
    assert (memory["depth"], memory["readLatency"], memory["writeLatency"], memory["readUnderWrite"]) == (16, 1, 2, "old")
    assert memory["memberIds"] == [inventory["reader"]["id"], None, inventory["writer"]["id"]]
    for name, operation, children in (("reader", "OP_READ_MEM", 1), ("writer", "OP_WRITE_MEM", 2)):
        port = inventory[name]
        assert port["parentId"] == memory["id"] and port["clockId"] == clock["id"]
        tree = port["memTree"]
        root = next(expression for expression in tree["nodes"] if expression["id"] == tree["root"])
        assert root["memoryNodeId"] == memory["id"] and root["op"] == operation
        assert len(root["children"]) == children
    print_tree = inventory["effect"]["assignTrees"][0]
    print_expression = next(expression for expression in print_tree["nodes"] if expression["id"] == print_tree["root"])
    assert print_expression["op"] == "OP_PRINTF" and print_expression["strVal"] == 'payload=%x\\n"'
    external = inventory["external"]
    assert external["externalDefname"] == "NativeDpi"
    assert external["parameters"] == [{"integer": True, "value": "7"}, {"integer": False, "value": 'x\\z"'}]
    assert external["boundaryPortIds"] == [clock["id"], None, inventory["b"]["id"]]
    node = next(node for node in graph["nodes"] if node["name"] == "destination")
    assert len(node["assignTrees"]) == 2
    writers = []
    for tree, expected_null, expected_condition, expected_data in zip(
            node["assignTrees"], (2, 1), ("c0", "c1"), ("a", "b")):
        expressions = {expression["id"]: expression for expression in tree["nodes"]}
        root = expressions[tree["root"]]
        assert root["op"] == "OP_WHEN" and len(root["children"]) == 3, root
        assert root["children"][expected_null] is None, root
        assert expressions[root["children"][0]]["node"] == expected_condition
        assert expressions[root["children"][3 - expected_null]]["node"] == expected_data
        writers.append((root, expressions))
    # Independent ordered-assignment truth table: an absent arm preserves the
    # previous write, and the later false-only writer overrides when enabled.
    for c0, c1, expected in ((False, False, 0xCD), (False, True, None),
                             (True, False, 0xCD), (True, True, 0xAB)):
        inputs = {"c0": c0, "c1": c1, "a": 0xAB, "b": 0xCD}
        actual = None
        for root, expressions in writers:
            condition = inputs[expressions[root["children"][0]]["node"]]
            branch = root["children"][1 if condition else 2]
            if branch is not None:
                actual = inputs[expressions[branch]["node"]]
        assert actual == expected, (c0, c1, actual, expected)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--binary", type=Path, required=True)
    parser.add_argument("--fixture", type=Path, required=True)
    parser.add_argument("--zero-fixture", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True)
    args = parser.parse_args()
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    check_partial_assignment_dump(args.work / "synthetic/PartialAssignments_partial.json")
    stages = ",".join(STAGES)
    digest = hashlib.sha256(args.fixture.read_bytes()).hexdigest()
    dump_flags = ["--dump-json", "--dump-assign-tree", f"--dump-stages={stages}",
                  "--stop-after-stage=RemoveDeadNodes1"]
    captured = run(args.binary, args.fixture, args.work, "captured", [*dump_flags,
        f"--semantic-node-exchange={args.work / 'exchange'}", "--semantic-node-exchange-mode=snapshot",
        "--semantic-node-exchange-stage=F32", f"--trace-input-sha256={digest}",
        f"--timing-output={args.work / 'captured-timing.jsonl'}"])
    plain = run(args.binary, args.fixture, args.work, "plain", dump_flags)
    snapshots, graphs, run_ids, snapshot_ids = [], [], set(), set()
    for index, stage in enumerate(STAGES):
        path = args.work / "exchange" / f"P{index}"
        meta, rows = table(path / "nodes.tsv")
        assert meta["stage"] == stage and meta["input_identity"]["sha256"] == digest
        run_ids.add(meta["run_id"])
        snapshot_ids.add(meta["snapshot_id"])
        nodes = {int(row["node_id"]): json.loads(row["name_path_json"]) for row in rows}
        assert len(nodes) == len(rows) == len({tuple(path) for path in nodes.values()})
        detail_meta, detail_rows = table(path / "node-details.tsv")
        assert detail_meta["detail_schema"] == "gsim.node-details.v1"
        assert {int(row["node_id"]) for row in detail_rows} == nodes.keys()
        edge_meta, edges = table(path / "connections.tsv")
        assert edge_meta["snapshot_id"] == meta["snapshot_id"]
        for edge in edges:
            assert int(edge["target_node_id"]) in nodes
            assert edge["resolution"] == "resolved", edge
            assert int(edge["source_node_id"]) in nodes
        slice_meta, slices = table(path / "bit-slices.tsv")
        assert slice_meta["schema"] == "semantic-node-bit-slices.v1"
        assert slice_meta["snapshot_id"] == meta["snapshot_id"]
        if index < 3:
            assert not slices
        snapshots.append(nodes)
        filename = f"PostDceSemanticNodes_{index}{stage}.json"
        assert (captured / filename).read_bytes() == (plain / filename).read_bytes(), filename
        graphs.append(json.loads((captured / filename).read_text()))
    assert len(run_ids) == 1 and len(snapshot_ids) == 5
    assert snapshots[0] == snapshots[1] == snapshots[2], "ExprOpt/UsedBits changed Node identities"
    condition = next(node for node, path in snapshots[0].items() if path[-1] == "condition")
    assert condition in snapshots[1] and condition in snapshots[2]
    assert condition not in snapshots[4], "explicit second DCE failed to reclaim unused condition"
    _, slices = table(args.work / "exchange/P3/bit-slices.tsv")
    assert slices, "fixture did not exercise native SplitNodes"
    for row in slices:
        parent, child = int(row["before_node_id"]), int(row["after_node_id"])
        assert parent in snapshots[2] and parent not in snapshots[3]
        assert child in snapshots[3] and child not in snapshots[2]
        assert int(row["width"]) > 0 and int(row["low"]) >= 0
    assert snapshots[4].items() <= snapshots[3].items(), "second DCE changed surviving identity"
    timings = [json.loads(line) for line in (args.work / "captured-timing.jsonl").read_text().splitlines()]
    passes = [record for record in timings if record["scope"] == "pass"]
    assert passes[-1]["pass_instance"] == "RemoveDeadNodes1#0"
    assert not any(record["stage"] == "ConstantAnalysis" for record in timings)
    mask = (1 << 128) - 1
    randomizer = random.Random(0xF32)
    cases = [(0, 0, 0), ((1 << 256) - 1, 0, mask), (1 << 255, 1, 1 << 128)]
    cases.extend((randomizer.getrandbits(256), randomizer.getrandbits(256), randomizer.getrandbits(256))
                 for _ in range(32))
    for a, b, state in cases:
        expected = {"low": (a ^ b) & mask, "high": (a ^ b) >> 128,
                    "regLow": state & mask, "regHigh": state >> 128, "collision": a & mask}
        for graph in graphs:
            assert evaluate(graph, a, b, state) == expected
    negative_cases = [
        ["--semantic-node-exchange-mode=snapshot", "--semantic-node-exchange-stage=F32",
         "--stop-after-stage=ConstantAnalysis"],
        ["--semantic-node-exchange-mode=trace", "--semantic-node-exchange-stage=F32"],
        ["--semantic-node-exchange-mode=snapshot", "--semantic-node-exchange-stage=NoSuchStage"],
    ]
    for index, flags in enumerate(negative_cases):
        run(args.binary, args.fixture, args.work, f"rejected-{index}",
            [f"--semantic-node-exchange={args.work / f'rejected-exchange-{index}'}", *flags], succeeds=False)
    zero_exchange = args.work / 'zero-width-exchange'
    run(args.binary, args.zero_fixture, args.work, 'zero-width', [
        f'--semantic-node-exchange={zero_exchange}', '--semantic-node-exchange-mode=snapshot',
        '--semantic-node-exchange-stage=F32'])
    _, zero_p2 = table(zero_exchange / 'P2/node-details.tsv')
    zero_ids = {node['node_id'] for node in zero_p2 if int(node['width']) == 0}
    assert zero_ids, 'fixture did not narrow a retained Node to zero bits'
    _, zero_p3 = table(zero_exchange / 'P3/node-details.tsv')
    assert zero_ids <= {node['node_id'] for node in zero_p3}, 'SplitNodes performed an implicit DCE'
    _, zero_slices = table(zero_exchange / 'P3/bit-slices.tsv')
    assert zero_slices, 'fixture did not split the parent of a zero-width expression'
    for index in (3, 4):
        _, zero_edges = table(zero_exchange / f'P{index}/connections.tsv')
        assert all(edge['resolution'] == 'resolved' for edge in zero_edges), zero_edges
    report = {"schema": "gsim.f32-regression.v1", "complete": True, "passed": True,
              "boundaries": 5, "oracle_cases": len(cases), "native_bit_slices": len(slices),
              "snapshot_node_counts": [len(nodes) for nodes in snapshots], "negative_cases": len(negative_cases),
              "partial_assignment_cases": 4, "zero_width_split_reference": True}
    (args.work / "summary.json").write_text(json.dumps(report, indent=2) + "\n")
    print(json.dumps(report))


if __name__ == "__main__":
    main()
