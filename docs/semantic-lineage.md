# Native source semantic lineage

AST lowering records source identity on each `Node` before singleton removal,
clock optimization, and `splitArray`. Ordinary graph JSON declares
`semanticLineageVersion: 1`. Each ordinary node, memory, and expression-sidecar
node exports its `semantic` object directly at the current checkpoint:

- `path`: source identifier tokens, starting with instance names and ending with
  the declaration and bundle fields. The top module name is omitted.
- `scopeDepth`: the number of instance tokens in `path`.
- `role`: `value`, `register-current`, `register-next`, `predicate`,
  `memory-storage`, `effect`, or `memory-read-address`. A generated memory-address register also exports
  `endpoint: "current"` or `"next"`; its path names the actual mport.
- `shape`: original leaf vector extents, in outermost-first order, before
  singleton dimensions are removed.
- `shapeFieldDepths`: one entry per vector axis. Depth zero inserts the vector
  after the declaration; depth one inserts it after the first field, and so on.
- `indices`: one entry per original vector axis. `-1` leaves the axis open;
  nonnegative entries select an actual source member. Removed singleton axes
  select zero. Scalar nodes have empty shape, depth, and index lists.
- `line`: the parser source line, using the explicit generated-source line when
  available. Declaration identity does not depend on this line.
- `originRole: "memory-storage"` and `storageDepth`: original memory storage
  identity and depth, retained when a depth-one memory becomes a physical
  register. Its physical role remains `register-current` or `register-next`.
  Storage depth is separate from the data leaf's vector `shape`.
- `statementKind`: `printf`, `assert`, or `stop` for an `effect`.

For `values: {data: UInt<8>[2]}[1]` inside instance `child`, a physical member
selected from `values[0].data[1]` exports:

```json
{"path":["child","values","data"],"scopeDepth":1,"role":"value",
 "shape":[1,2],"shapeFieldDepths":[0,1],"indices":[0,1]}
```

A split register's current and next endpoints have the same source path and
member projection, with distinct roles. A FIRRTL `when` on absolute source line
10 inside `child` has path `["child", "when@10"]` and role `predicate`; its
physical `WHEN_COND_10` name is not used as a source declaration.
An effect on source line 25 has path `["effect@25"]`, independent of an optional
source label or a generated physical name. It anchors the effect operation,
rather than a data-value endpoint.

Paths come from native AST identifier tokens and aggregate membership, including
rebasing aggregate node aliases and CHIRRTL mports. They are never reconstructed
by splitting a physical name at configurable separators. `Node::dup` and
`arrayMemberNode` preserve them, so name collisions such as bundle field
`data_0` versus member `data[0]` remain distinguishable after physical renaming.
The split node writes its member indices using the retained original-axis map,
including singleton axes already removed from the executable representation.

`sourceAggregates` also export `semanticPath` and `semanticScopeDepth`, and
`sourceScopes` export `semanticPath`, in their existing independent inventories.
These paths distinguish aggregate and scope objects from executable leaf nodes.
The empty top scope has path `[]`.

F29 additionally exports top-level `nodePath` for each actual Node in both
ordinary and expression-sidecar inventories. This is the current object's
identity, distinct from the immutable `semantic.path` origin. Init derives it
from AST tokens and explicit endpoint roles: register next appends `$NEXT`,
memory storage inserts `$storage` after the declaration, and a generated memory
address register adds its own `$address` endpoint (plus `$NEXT` for next state).
Address-pipeline stage correspondence between engines remains a separate check.

At the split site, known member coordinates append their native suffix to the
leaf token: `state` becomes `state_0`, and `state$NEXT` becomes `state$NEXT_0`.
At a name collision, the existing Node keeps its name and current identity.
The newly created member appends `_0` until its name is free, then immediately
registers the name so later members also avoid it. Its current identity uses
the same coordinate and collision suffix. Thus the original source field
`["bundle","data_0"]` keeps current `nodePath` `["bundle","data_0"]`,
while the array member from source `["bundle","data"]` at coordinate `[0]`
uses `["bundle","data_0_0"]`. If `r_3` and `r_3_0` already exist, a new
member from `r[3]` uses `r_3_0_0`. Different array parents whose coordinates
produce the same preferred name also receive distinct names.
These identities are maintained by the producer when creating the objects.
Consumers do not parse final display names or projection suffixes.
Only changed Nodes allocate a compact identity suffix; unchanged Nodes do not
store another copy of their complete path. `Node::dup` preserves this state.

This is a source correspondence contract. Matching metadata does not certify
expression equivalence, state update/event behavior, or four-state semantics.
In particular, clock optimization keeps the source identity even when it changes
an executable node's status or removes its active reset expression.

`make test-semantic-lineage` verifies structured paths, interleaved bundle/vector
geometry, removed singleton axes, split register endpoints, generated predicate
identity, original Node names, repeated and cross-parent name collisions, and
register bindings at Init, TopoSort, and InferAllWidth. The same fixture runs
with and without native tracing and requires identical graph JSON at each stage.
The source aggregate, memory, and expression inventory tests additionally cover
mport/address origins, depth-one-memory replacement, aggregate aliases, and
ordinary/sidecar consistency.
