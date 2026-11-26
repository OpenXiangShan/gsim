#!/usr/bin/env python3
import argparse
import json
from pathlib import Path


def read_table(path, expected_schema):
    with path.open(encoding="utf-8", newline="") as stream:
        metadata_line = stream.readline().rstrip("\n")
        if not metadata_line.startswith("#meta\t"):
            raise ValueError(f"missing metadata in {path}")
        metadata = json.loads(metadata_line.split("\t", 1)[1])
        if metadata.get("schema") != expected_schema:
            raise ValueError(f"unexpected schema in {path}: {metadata}")
        header = stream.readline().rstrip("\n").split("\t")
        rows = []
        footer_line = ""
        for line in stream:
            if line.startswith("#footer\t"):
                footer_line = line.rstrip("\n")
                break
            fields = line.rstrip("\n").split("\t")
            if len(fields) != len(header):
                raise ValueError(f"invalid TSV row in {path}")
            rows.append(dict(zip(header, fields)))
        if not footer_line.startswith("#footer\t"):
            raise ValueError(f"missing footer in {path}")
        footer = json.loads(footer_line.split("\t", 1)[1])
        if footer.get("complete") is not True or footer.get("rowCount") != len(rows):
            raise ValueError(f"incomplete row count in {path}: {footer}, actual {len(rows)}")
        return rows


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--directory", required=True, type=Path)
    args = parser.parse_args()
    states = read_table(args.directory / "states.tsv", "gsim.f36.states.v1")
    actions = read_table(args.directory / "actions.tsv", "gsim.f36.actions.v1")
    memories = [row for row in states if row["native_kind"] == "NODE_MEMORY"]
    if not memories:
        raise ValueError("fixture did not retain a live memory state")
    memory_ids = {row["state_id"] for row in memories}
    if any(not row["depth"] or not row["read_latency"] or not row["write_latency"] for row in memories):
        raise ValueError("memory geometry or latency is missing")
    memory_actions = [row for row in actions if row["owner_state_id"] in memory_ids]
    if not any(row["action_kind"] == "read-access" for row in memory_actions):
        raise ValueError("live memory read access missing")
    if not any(row["action_kind"] == "write-port" for row in memory_actions):
        raise ValueError("live memory write access missing")
    print(f"state/action inventory passed: {len(states)} states, {len(actions)} actions, {len(memories)} memories")


if __name__ == "__main__":
    main()
