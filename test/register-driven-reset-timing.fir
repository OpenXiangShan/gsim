FIRRTL version 3.3.0
circuit RegisterDrivenResetTiming :
  module RegisterDrivenResetTiming :
    input clock : Clock
    input reset : UInt<1>
    input kill : UInt<1>
    input in : UInt<8>
    output out : UInt<8>

    regreset killed : UInt<1>, clock, reset, UInt<1>(0h1)
    connect killed, kill

    regreset value : UInt<8>, clock, killed, UInt<8>(0h11)
    connect value, in
    connect out, value
