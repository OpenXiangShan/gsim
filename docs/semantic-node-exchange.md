# Public SemanticNode exchange

`semantic-node-exchange.v1` exports the current named Node boundaries. It does
not export ENode payloads, scheduling edges, or the AST aggregate/scope inventory.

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

Snapshot mode writes only `nodes.tsv` and `connections.tsv`. Its stage can be
`Init` or `SplitArray` (default). `--trace-input-sha256` optionally supplies a
caller-verified source identity to either export mode.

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
