"""Check native semantic lineage at the live post-split checkpoint."""
import argparse
import json
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--work", type=Path, required=True)
    args = parser.parse_args()
    stages = [json.loads((args.work / ("DumpSemanticLineage_" + stage + ".json")).read_text())
              for stage in ("0Init", "1TopoSort", "2InferAllWidth")]
    initial = {node["id"]: node for node in stages[0]["nodes"]}
    for graph in stages:
        assert len({node["name"] for node in graph["nodes"]}) == len(graph["nodes"])
        assert len({tuple(node["nodePath"]) for node in graph["nodes"]}) == len(graph["nodes"])
        for node in graph["nodes"]:
            semantic = node["semantic"]
            assert semantic["path"] and all(semantic["path"])
            assert node["nodePath"] and all(node["nodePath"])
            assert 0 <= semantic["scopeDepth"] < len(semantic["path"])
            assert len(semantic["shape"]) == len(semantic["shapeFieldDepths"]) == len(semantic["indices"])
            for index, extent in zip(semantic["indices"], semantic["shape"]):
                assert -1 <= index < extent
            if node["id"] in initial:
                assert semantic == initial[node["id"]]["semantic"]
                assert node["name"] == initial[node["id"]]["name"]
                assert node["nodePath"] == initial[node["id"]]["nodePath"]
    live = stages[1]["nodes"]
    original = next(node for node in live if node["semantic"]["path"] == ["bundle", "data_0"])
    assert original["name"].endswith("data_0")
    assert initial[original["id"]]["nodePath"] == ["bundle", "data_0"]
    assert original["nodePath"] == ["bundle", "data_0"]
    split_data = [node for node in live if node["semantic"]["path"] == ["bundle", "data"]]
    assert {tuple(node["semantic"]["indices"]) for node in split_data} == {(0,), (1,)}
    for node in split_data:
        assert node["semantic"]["shape"] == [2]
        assert node["semantic"]["shapeFieldDepths"] == [1]
    assert {tuple(node["nodePath"]) for node in split_data} == {
        ("bundle", "data_0_0"), ("bundle", "data_1")}
    r_members = [node for node in live if node["semantic"]["path"] == ["r"]]
    assert {tuple(node["semantic"]["indices"]) for node in r_members} == {(0,), (1,), (2,), (3,)}
    r_three = next(node for node in r_members if node["semantic"]["indices"] == [3])
    assert r_three["name"] == "r_3_0_0"
    assert r_three["nodePath"] == ["r_3_0_0"]
    for path in (["r_3"], ["r_3_0"]):
        preserved = next(node for node in live if node["semantic"]["path"] == path)
        assert preserved["id"] in initial and preserved["nodePath"] == path
    overlap = next(node for node in live if node["semantic"]["path"] == ["overlap"] and
                   node["semantic"]["indices"] == [0, 0])
    overlap_zero = next(node for node in live if node["semantic"]["path"] == ["overlap_0"] and
                        node["semantic"]["indices"] == [0])
    assert {overlap["name"], overlap_zero["name"]} == {"overlap_0_0", "overlap_0_0_0"}
    assert {tuple(overlap["nodePath"]), tuple(overlap_zero["nodePath"])} == {
        ("overlap_0_0",), ("overlap_0_0_0",)}
    registers = {node["id"]: node for node in live if node["type"] in ("NODE_REG_SRC", "NODE_REG_DST")}
    for node in registers.values():
        source, destination = registers[node["regSourceId"]], registers[node["regDestinationId"]]
        assert source["type"] == "NODE_REG_SRC" and destination["type"] == "NODE_REG_DST"
        assert source["regNextId"] == destination["id"] and destination["regNextId"] == source["id"]
    collide_zero = next(node for node in live if node["semantic"]["path"] == ["collide"] and
                        node["semantic"]["indices"] == [0] and node["type"] == "NODE_REG_SRC")
    assert collide_zero["name"] == "collide_0_0_0"
    assert collide_zero["nodePath"] == ["collide_0_0_0"]
    input_data = [node for node in live if node["semantic"]["path"] == ["child", "values", "data"]]
    assert input_data
    for node in input_data:
        assert node["semantic"]["scopeDepth"] == 1
        assert node["semantic"]["shape"] == [1, 2]
        assert node["semantic"]["shapeFieldDepths"] == [0, 1]
        assert node["semantic"]["indices"][0] == 0
    state = [node for node in live if node["semantic"]["path"] == ["child", "state"]]
    assert len(state) == 4
    assert {(node["semantic"]["role"], tuple(node["semantic"]["indices"])) for node in state} == {
        (role, (index, 0)) for role in ("register-current", "register-next") for index in (0, 1)}
    for node in state:
        assert node["semantic"]["shape"] == [2, 1]
        assert node["semantic"]["shapeFieldDepths"] == [0, 0]
    assert {tuple(node["nodePath"]) for node in state} == {
        ("child", "state_0"), ("child", "state_1"),
        ("child", "state$NEXT_0"), ("child", "state$NEXT_1")}
    condition = next(node for node in live if node["semantic"]["role"] == "predicate")
    assert condition["semantic"]["path"] == ["child", "when@10"]
    effects = [node for node in live if node["semantic"]["role"] == "effect"]
    assert {node["semantic"]["statementKind"] for node in effects} == {"printf", "assert", "stop"}
    for node in effects:
        assert node["semantic"]["path"] == ["effect@" + str(node["semantic"]["line"])]
    assert {tuple(node["semantic"]["path"]) for node in effects} == {
        ("effect@25",), ("effect@26",), ("effect@27",)}
    print(json.dumps({"native_path_stages": len(stages), "split_state_endpoints": len(state),
                      "singleton_and_interleaved_geometry": True, "original_names_preserved": True,
                      "cross_parent_and_repeated_name_collisions": True,
                      "public_names_unique": True, "register_pairs_preserved": True}))


if __name__ == "__main__":
    main()
