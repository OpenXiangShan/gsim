"""Verify native DCE journals, preparation identity and traced/plain IR parity."""

import argparse
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / 'scripts'))
from semantic_node_exchange import HEADERS, parsed_row, verify_bundle, verify_snapshot


def rows(path):
    with path.open() as stream:
        metadata = json.loads(next(stream).split('\t', 1)[1])
        header = next(stream).rstrip('\n').split('\t')
        result = {}
        for line in stream:
            if line.startswith('#footer\t'):
                assert json.loads(line.split('\t', 1)[1])['complete'] is True
                break
            values = line.rstrip('\n').split('\t')
            row = dict(zip(header, values))
            result[int(values[0])] = row
    return metadata, result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--work', type=Path, required=True)
    work = parser.parse_args().work
    for relative in ('synthetic/native', 'pipeline/split', 'pipeline/dce', 'dce'):
        report = verify_bundle(work / relative)
        assert report['replay_exact'] is True
        if not relative.endswith('/split'):
            assert report['header']['pass'] == 'removeDeadNodes'
            assert report['header']['pass_instance'] == 'RemoveDeadNodes#0'
            assert set(report['actions']) <= {'delete'}
            assert report['decisions'] > 0
    assert verify_bundle(work / 'synthetic/empty')['events'] == 0
    retired_clock = verify_bundle(work / 'synthetic/retired-clock')
    assert retired_clock['replay_exact'] is True
    assert retired_clock['actions'] == {'replace': 1}
    for stage in ('SplitArray', 'InferAllWidth', 'RemoveDeadNodes0'):
        traced = list((work / 'pipeline').glob(f'*{stage}.json'))
        plain = list((work / 'plain').glob(f'*{stage}.json'))
        assert len(traced) == len(plain) == 1
        assert json.loads(traced[0].read_text()) == json.loads(plain[0].read_text()), stage
    for root in (work / 'pipeline', work / 'dce'):
        bridge = root / 'preparation'
        summary = json.loads((bridge / 'summary.json').read_text())
        assert summary['complete'] is True and summary['nodeIdentityStable'] is True
        before_meta, before = rows(bridge / 'before.nodes.tsv')
        after_meta, after = rows(bridge / 'after.nodes.tsv')
        dce_directory = root / 'dce' if root.name == 'pipeline' else root
        dce_meta, dce_before = rows(dce_directory / 'before.nodes.tsv')
        assert before == after == dce_before
        assert summary['before_snapshot_id'] == before_meta['snapshot_id']
        assert summary['after_snapshot_id'] == after_meta['snapshot_id']
        assert after_meta['run_id'] == dce_meta['run_id'] == summary['run_id']
        assert after_meta['stage'] == dce_meta['stage'] == 'InferAllWidth'
        for table in ('nodes', 'connections'):
            _, prep_after = rows(bridge / f'after.{table}.tsv')
            _, actual_before = rows(dce_directory / f'before.{table}.tsv')
            # Independent sessions assign their own immutable connection IDs.
            assert {tuple(value.items())[1:] for value in prep_after.values()} == {
                tuple(value.items())[1:] for value in actual_before.values()}
        _, dce_after = rows(dce_directory / 'after.nodes.tsv')
        names = {row['native_name'] for row in dce_after.values()}
        assert 'r_3' in names and 'r_2' not in names
        assert 'unused' in names and 'aliasClock' in names
        assert {'gatedClock', 'gate$Q', 'gate$CK', 'gate$E', 'gate$TE'} <= names
        by_name = {row['native_name']: identifier for identifier, row in dce_after.items()}
        with (dce_directory / 'evolution.tsv').open() as stream:
            assert next(stream) == '\t'.join(HEADERS['evolution']) + '\n'
            clock_witnesses = set()
            for line in stream:
                row = parsed_row(line, HEADERS['evolution'])
                if row['record'] == 'decision' and row['reason'] == 'live_clock_dependency':
                    detail = json.loads(row['detail_json'])
                    assert detail['outcome'] == 'retain'
                    clock_witnesses.add((int(row['object_id']), tuple(detail['blocker_node_ids'])))
        for clock_name, state_name in (('aliasClock', 'state'), ('gatedClock', 'gatedState')):
            assert (by_name[clock_name], (by_name[state_name],)) in clock_witnesses
        assert not any(name.startswith('deadMemory') or name.startswith('deadState') or name == 'deadWriter' for name in names)
    for relative, stage in (('snapshot-before', 'InferAllWidth'), ('snapshot-after', 'RemoveDeadNodes0')):
        report = verify_snapshot(work / relative)
        assert report['snapshot']['metadata']['stage'] == stage
        assert report['snapshot']['metadata']['pass_instance'] == 'RemoveDeadNodes#0'
    for mode in ('pipeline', 'plain'):
        timing = [json.loads(line) for line in (work / f'{mode}-timing.jsonl').read_text().splitlines()]
        first_dce = [row for row in timing if row['pass_instance'] == 'RemoveDeadNodes#0' and row['scope'] == 'pass']
        assert len(first_dce) == 1 and first_dce[0]['wall_s'] >= 0
        assert all(row['complete'] is True and row['clock'] == 'steady_clock' for row in timing)
    print('Native DCE exchange, static preparation, identity and trace/plain checks passed')


if __name__ == '__main__':
    main()
