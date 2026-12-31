# Test Inputs

- Any `*.fir` file in this directory is auto-discovered by `make fir-tests` and by the GitHub CI `fir-regression` job.
- A same-name `*.cpp` file is compiled with the generated model and run under
  AddressSanitizer and UndefinedBehaviorSanitizer.
- An optional same-name `*.flags` file supplies additional GSIM generator flags
  for that case; changing it invalidates the test result.
- array-narrowing.fir: Checks element-width truncation on two-dimensional
  register row connects, plus unsigned and signed whole-array narrowing and
  extension across native C++ storage widths.
- array-widening.fir: Checks signed and unsigned widening of vectors rebuilt
  from scalar members, including mixed constant/runtime elements.
- dshr-overshift.fir: Checks FIRRTL-defined dynamic right shifts at and beyond
  the operand width for both unsigned and signed values.
- dynamic-vector-index.fir: Checks in-bounds reads plus deterministic,
  memory-safe out-of-bounds reads and writes through dynamic vector indices.
- split-dynamic-array.fir: Checks dynamic-index writes to a split
  multi-dimensional array, including partial-row writes, mixed constant and
  dynamic indices, out-of-range indices, conditional writes and write priority.
- split-dynamic-index.fir: Checks dynamic-index writes to a split
  one-dimensional array, including in-range and out-of-range indices.
- Dynamic reads of a split array are lowered to a mux chain only for a
  one-dimensional array; multi-dimensional dynamic reads still hit `TODO()`
  in `updateWithSplittedArray`.
- input-narrowing.fir: Checks input normalization after used-width optimization,
  including comparisons and signed extension from narrowed ports.
- cat-eq-constant.fir: Checks constant slicing in the
  `cat(lhs, rhs) == constant` optimization.
- variadic-cat.fir checks nested and variadic concatenations, signed bits,
  constant runs, truncation, and slices spanning multiple operands. It checks
  four-field equality and shifted ORs over every 16-bit input combination.
- fst-wide-cat.fir reconstructs a 32,896-bit bus from 514 split segments at
  `--node-optimization-level=1` and checks every bit in two FST samples.
- repro-usefulreset.fir: Minimized FIR reproducer for GSIM issue #106, used to guard against ConstantAnalysis hangs and OOM regressions.
- signed-node-shr.fir: Checks constant propagation of a signed right shift
  whose operand is a node reference.
- signed-sub-wrap.fir: Checks signed subtraction across overflow boundaries,
  including truncated comparisons and full-width/shifted results.
- signed-rem-overflow.fir: Checks signed remainder for MIN/-1 and ordinary
  positive/negative operands, including constant divisors and narrowed results.
- signed-constant-slice.fir: Checks node splitting of shifts, bit selections,
  and padding applied to negative signed constants.
- signed-runtime-slice.fir: Checks that a full-width signed bit selection becomes
  unsigned without host sign-extension bits when concatenated with other bits.

- fst-activation-fields.fir: Checks that shared intermediate signals spanning
  supernodes appear in the FST after activation determines their model storage,
  and that an unused alias (`eliminated_alias`) is absent at default level 3.
  Its companion flags enable FST and limit supernodes to one node. The runtime
  checks the generated model, then reads the actual FST and verifies one 64-bit
  declaration per signal (`shared`, `cross`) and their values over four samples.
  Before the fix, the model computes correctly but both FST signals are missing.
  Run it with `make run-fir-test FIR_TEST=fst-activation-fields`.

- async-reset-constant.fir: Regression for `supersrc` using `prev` rather than
  `depPrev` so constant-driven `AsyncReset` wires with register-dependency edges
  stay reachable during `splitArray()`, and for dropping proven-false register
  resets before `mergeResetAll()`.

- reg-driven-reset.fir: Checks register-driven synchronous reset activation
  without a 1-cycle `$RESET` shadow lag, and reset-only register-driven
  `AsyncReset` activation when the driving register has no ordinary consumers.

- fst-named-nodes.fir: Checks `--node-optimization-level=1` waveform recovery
  across named alias chains, DCE recovery over underscored intermediates,
  used-width preservation, scalar and wide (>64-bit) constants, split 256-bit
  registers, signed expressions, retained `rdwr mport` ports on underscored
  memories (with sibling writers kept alive and pre-write sampled values
  preserved), and empty-array filtering with unlimited array limits.

- fst-module-io.fir: Checks `--node-optimization-level=2` waveform retention
  for child module IO ports (including underscored ports) while verifying that
  eliminated internal signals are absent from the FST.

- init-zero-state.fir: Checks that `init()` zeroes the full byte span between
  `_var_start` and `_var_end` across registers, `$NEXT` fields, and outputs.

- chained-sync-reset.fir: Checks same-edge pre-reset sampling for chained
  synchronous resets (`q1 -> q2 -> r`), constant-`$NEXT` reset drivers, and a
  sync-reset register driving an `AsyncReset` via `$NEXT` staging.

- top-async-reset-reassert.fir: Checks reassertion and multi-cycle holding of a
  top-level `AsyncReset` input driving both async and sync resets with constant
  data.

- array-alias-index.fir: Checks that array alias replacement traverses copied
  dynamic subscript expressions, including chained index aliases. The runtime
  compares same-cycle allocation and event updates against an independent model.

- fst-custom-timestamp.fir: Checks caller-provided FST dump timestamps (including
  `t = 0` and non-unit steps independent of `gsim_cycle`), `const`-qualified
  `get_cycles()`, the 0-arg `dump()` overload, `stderr` warnings and ignore
  behavior for duplicate/non-monotonic timestamps, timestamp state reset across
  `setWaveformPath()`, disabled-waveform suppression, and non-collision with
  top-level FIRRTL signals named `last_dump` / `didDump`.
  Run it with `make run-fir-test FIR_TEST=fst-custom-timestamp`.
 
- chisel7-assert-args.fir: Checks Chisel 7 `circt_chisel_ifelsefatal` asserts
  with format arguments (`%d`, `%x`, `%b`, `%c`, `%%`, 64-bit and constant
  operands, both top-level and inside `when`/`layerblock`), missing `format`
  fallback, legacy 3-operand FIRRTL `assert` compatibility, and elimination of
  `pred=0` asserts whose enable folds to `0` during instruction generation.

- signed-head.fir: Checks signed `head()` extraction across native (`SInt<16>`),
  non-native (`SInt<12>`), and wide (`SInt<100>`) inputs for both power-of-two
  and non-power-of-two result widths, including padded downstream uses, ensuring
  upper sign-extension bits neither get lost before shifting nor leak into the
  unsigned result.

- signed-pad-extend.fir: Checks runtime signed `pad()` to non-native and wide
  widths (`SInt<4>` to `SInt<12>`/`SInt<64>`/`SInt<100>`) fed into downstream
  signed operations (`lt`, `eq`, `shr`, `div`, `mul`), plus `ENode::compute`
  signed node widening (`nodePtr->width < ENode->width` triggered by constant
  pruning + alias replacement) across non-native and cross-32-bit widths.

- signed-sub-mixed-width.fir: Checks mixed-width signed subtraction where
  constant-pruned `mux` operands leave a narrow (`<= 32`-bit) signed child
  inside a wider (`64`/`100`-bit) `OP_SUB`, verifying proper sign extension
  without shift-count overflow UB.

- extmodule-vec.fir: Checks `extmodule` 1D and non-power-of-two 2D (`[3][2]`)
  input and output `Vec` ports, `Bundle`-nested `Vec` ports (with `flip` and a
  sibling scalar output), and `Vec`-of-`Bundle` ports, including downstream
  combinational and register activation when blackbox outputs update without
  top-level input changes.
