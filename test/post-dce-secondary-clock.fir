FIRRTL version 6.0.0
circuit PostDceSecondaryClock :
  extmodule TwoClocks :
    input clock : Clock
    output tck : Clock
    defname = TwoClocks
  module PostDceSecondaryClock :
    input clock : Clock
    output tck : Clock
    inst ext of TwoClocks
    connect ext.clock, clock
    connect tck, ext.tck
