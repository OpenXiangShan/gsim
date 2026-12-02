# Public SemanticNode exchange

`semantic-node-exchange.v1` exports the current named Node boundaries. Snapshot
mode also exports live Node adjacency for graph analysis.

```sh
gsim --semantic-node-exchange=ptmp/public-nodes \
  --stop-after-stage=SplitArray input.fir
```

The default `--semantic-node-exchange-mode=trace` writes five files:

- `before.nodes.tsv` and `before.connections.tsv`: actual Init inventory;
- `evolution.tsv`: the committed native splitArray transaction;
- `after.nodes.tsv` and `after.connections.tsv`: an independent actual SplitArray inventory.

Static tables describe one moment and contain no versions or history definitions.
Node columns are `node_id`, `name_path_json`, `native_name`. Connection columns are
`connection_id`, `source_node_id`, `target_node_id`, `kind`, `resolution`,
`candidate_sources_json`, `reason`. Every static file starts with `#meta` followed
by a tab and compact JSON, then the TSV header, and ends with a `#footer` JSON row.
Text fields escape backslashes, tabs, LF, and CR; NULL is `\N`. JSON values are
encoded before TSV escaping. Node paths use current native `identityPath()`;
unavailable paths are NULL. Numeric IDs are local to the declared native run,
graph and exchange session. They are not cross-engine matching keys.

Snapshot export requires no evolution recorder:

```sh
gsim --semantic-node-exchange=ptmp/init-nodes \
  --semantic-node-exchange-mode=snapshot --semantic-node-exchange-stage=Init \
  --stop-after-stage=Init input.fir
```

Snapshot mode writes `nodes.tsv`, `connections.tsv`, `node-details.tsv`,
`bit-slices.tsv`, `edges.tsv`, and `native-adjacency.tsv`. A snapshot stage
can be `Init`, `SplitArray` (default), `RemoveDeadNodes3`, or another stage
listed in `gsim --help`. `--trace-input-sha256` optionally supplies a
caller-verified source identity to either export mode.

`edges.tsv` projects resolved `dependency` connections onto `src_id` and
`dst_id`, ordered by the two numeric IDs. It keeps actual self edges. For
example, a dependency from Node 17 to Node 42 yields `17<TAB>42`.
`native-adjacency.tsv` uses the same columns for `Node::next` pairs whose
endpoints are live in the snapshot. Both tables use the snapshot identity
metadata and completion footer.

`synchronous-reset-reads.tsv` records the source of each resolved dependency
read by a `UINTRESET` register's native reset tree, the current-state Node and
its live paired next-state Node. Rows contain `src_id`, `current_id` and
`next_id`, ordered by those IDs. GSIM's `mergeResetAll` uses this reset tree
for both state endpoints.

To export the native transactions through the fourth dead-node elimination:

```sh
gsim --semantic-node-exchange=ptmp/pipeline \
  --semantic-node-exchange-pass=pipeline \
  --stop-after-stage=RemoveDeadNodes3 input.fir
```

| Directory | After stage |
| --- | --- |
| `split` | `SplitArray` |
| `detect-loop` | `DetectLoop` |
| `topo-sort` | `TopoSort` |
| `infer-width` | `InferAllWidth` |
| `dce` | `RemoveDeadNodes0` |
| `expr-opt` | `ExprOpt` |
| `used-bits` | `UsedBits` |
| `split-nodes` | `SplitNodes` |
| `dce-1` | `RemoveDeadNodes1` |
| `constant-analysis` | `ConstantAnalysis` |
| `dce-2` | `RemoveDeadNodes2` |
| `alias-analysis` | `AliasAnalysis` |
| `pattern-detect` | `PatternDetect` |
| `common-expr` | `CommonExpr` |
| `dce-3` | `RemoveDeadNodes3` |

Each directory has its own before and after inventories and replay journal.
Supply an after-stage name to `--semantic-node-exchange-pass` to export only
that pass. The legacy `dce` selector and pipeline also export the preparation
bridge from `SplitArray` to `InferAllWidth`. The GSIM Node inventory begins
after `Init`, which converts the FIRRTL AST to a graph.

The newly traced rewrite stages write `native-mutations.jsonl` beside their
journals. Its header binds the pass and both snapshot IDs. Rows have sequential
`seq`, `action`, `reason` and `node_id` fields. Depending on the action, a row
carries the actual replacement expression, representative ID, bit slice
geometry, constant literal, or property change. An expression reference
identifies the native ENode and its optional referenced Node. The footer records
completion and the mutation count. DetectLoop validates dependency cycles and
TopoSort schedules SuperNodes, so both have empty public Node mutation streams.
Constant materialization records the value while preserving the source catalog
identity used by the public inventory.

Connections come from active assign/reset expression Node references and left
hand side index reads. The destination leaf itself is excluded. Direct clock
references contribute dependencies. The actual register pair supplies next to
current `state_update`, including the synthesized current assignment without
misclassifying that assignment as a combinational dependency. Actual memory
expressions/ports supply `storage_read` and `storage_write`; external port fields
and active external expressions supply directed `external_binding`. Repeated
reads are deduplicated. Actual self references remain self dependencies.

The extractor never reads `prev/next`, `depPrev/depNext`, or AST-only cached trees.
An unsupported active operation, missing live reference or unsupported external
port direction produces an unresolved diagnostic and partial category coverage.
Candidates are only native evidenced live Nodes. Unresolved diagnostics are not
established edges, and complete TSV output does not imply complete semantic
connection coverage.

`SemanticNodeExchange` records dirty owners and separate parent/member lineage
at real split, rename, consumer/shared-expression rewrite and register-pair sites.
The current and next array parents each record only their own generated members
and native member coordinates. These sites form one atomic splitArray event;
consumer touches do not acquire split lineage. The pass commits its Node and
connection journal before returning. The driver independently captures after
and verifies replay, then serializes the already committed journal. No after
snapshot or JSON dump can backfill missing native rewrite evidence. Explicit
same-ID touches appear as before/after edits even when public rows are identical.

`make test-semantic-node-exchange` builds native extraction/journal fixtures,
runs CLI trace and snapshot examples, and compares ordinary traced/untraced JSON.
The public replay reader lives in the playground's `scripts/semantic_node_exchange.py`.
