FIRRTL version 3.3.0
circuit RegisterDrivenReset :
  module Child :
    input clock : Clock
    input reset : Reset
    input in : UInt<8>
    output out : UInt<8>

    regreset value : UInt<8>, clock, reset, UInt<8>(0h22)
    connect value, in
    connect out, value

  module RegisterDrivenReset :
    input clock : Clock
    input reset : UInt<1>
    input in : UInt<8>
    output direct : UInt<8>
    output child : UInt<8>

    reg delayed : UInt<1>, clock
    connect delayed, reset

    regreset value : UInt<8>, clock, delayed, UInt<8>(0h11)
    connect value, in
    connect direct, value

    inst c of Child
    connect c.clock, clock
    connect c.reset, delayed
    connect c.in, in
    connect child, c.out
