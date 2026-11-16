# Test Inputs

- Any `*.fir` file in this directory is auto-discovered by `make fir-tests` and by the GitHub CI `fir-regression` job.
- repro-usefulreset.fir: Minimized FIR reproducer for GSIM issue #106, used to guard against ConstantAnalysis hangs and OOM regressions.

### First DCE SemanticNode exchange

`make test-dce-semantic-node-exchange` covers the first `removeDeadNodes`,
after `InferAllWidth` and before `ExprOpt`. Set `BUILD_DIR` and
`DCE_EXCHANGE_TEST_OUTPUT` under the playground's `ptmp/firrtl-ingest/F31/`
when running from the shared workspace. The existing
`make test-semantic-node-exchange` remains the splitArray compatibility test.

The optional CLI `--semantic-node-exchange-pass` accepts:

| Value | Output under `--semantic-node-exchange=DIR` |
| --- | --- |
| `splitArray` (default) | Existing Init to SplitArray five-file bundle |
| `dce` | First DCE five-file bundle, plus `preparation/` |
| `pipeline` | `split/`, `preparation/`, and `dce/` |

The DCE before stage is `InferAllWidth`; its after stage is
`RemoveDeadNodes0`, with `pass=removeDeadNodes` and
`pass_instance=RemoveDeadNodes#0`. `--stop-after-stage=RemoveDeadNodes0`
selects that unique boundary; the old `RemoveDeadNodes` stop name still works.
Snapshot mode also accepts `InferAllWidth` and `RemoveDeadNodes0`.

`preparation/` contains two static nodes/connections pairs and `summary.json`.
It checks stable native IDs, names and paths between SplitArray and
InferAllWidth, and reports connection changes caused by width normalization.
It has no evolution file: it is not a pass mutation journal. Its after snapshot
and the DCE before snapshot are independent captures with distinct session and
snapshot IDs; their Node/connection bodies agree after ignoring session-local
connection IDs. All captures share the native `run_id` and graph identity.
Pass `--trace-input-sha256` to bind them to the input hash.

DCE records deletion evidence at each native DEAD mark, including an empty
memory's retirement. A compact incident index is built from the before snapshot
during setup. Marking a Node records its affected connections, and in-pass
commit fixes the delete journal and coverage counts using those records. It
does not capture another full graph or copy surviving Nodes during the pass.
After the pass, an independent actual capture must exactly match replay,
including IDs/names/paths, all connections, unresolved candidates and coverage.
No new or renamed surviving Node is accepted. Failed sessions remove stale
completion files before starting and never publish an evolution success footer.

Retain decisions record the first actual witness: output/effect/external roots,
native `prev`, state next/reset, clock, memory reader/writer linkage or protected
interfaces. `prev` may conservatively retain dependencies removed by width
normalization; the preparation bridge exposes that distinction. Node names are
never recomputed to fill deleted suffixes.

The clock regression covers a supported FIRRTL `ClockGate` plus a separate
eight-cycle native state/event oracle with an explicit expected output sequence.
DCE now retains a live Node's actual `clock` reference and its dependencies;
the old `prev` walk omitted that field. This fixes a dangling native event
dependency. The cycle backend already lowers clock gates into next-state
conditions and does not consume `Node::clock` after ingest; this test does not
claim a demonstrated compiled-backend numerical bug or general multi-clock
simulation support.

`--timing-output=PATH` optionally writes `gsim-stage-timing.v1` JSONL records
with `stage`, unique `pass_instance`, `scope=pass|boundary`, `wall_s`,
`clock=steady_clock`, and `complete=true`. Pass time includes DCE, reconnect and
native trace commit. Boundary time separately includes snapshot setup,
independent checks and TSV output. Without an exchange option, no preparation
or trace snapshots are built; the same binary and unique stop stage can measure
the normal first DCE.
- dump-memory-inventory.fir: Memory storage and external-boundary JSON inventory; validate with `make test-memory-inventory`.
- `make test-source-aggregate-inventory`: check original aggregate memberships, nested aggregate IDs, flips, scope traversal records, register-pair IDs, and generated origins across array splitting and source-name collisions. It also checks stable names for surviving original Nodes and unique live physical names and public `nodePath` values.

## Native semantic lineage

Array-member naming preserves original Node names. New children avoid both
original names and names already assigned to generated members.

`make test-semantic-lineage` checks source paths and member geometry carried
through singleton removal, member-name disambiguation, and array splitting; see
[`../docs/semantic-lineage.md`](../docs/semantic-lineage.md).
