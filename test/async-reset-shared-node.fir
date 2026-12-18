FIRRTL version 4.0.0
circuit AsyncResetSharedNode :
  public module AsyncResetSharedNode :
    input clock : Clock
    input reset : UInt<1>
    input in : UInt<8>
    output out : UInt<8>

    regreset pipe : UInt<3>, clock, asAsyncReset(reset), UInt<3>(0h7)
    connect pipe, cat(bits(pipe, 1, 0), UInt<1>(0h0))
    node raw = bits(pipe, 2, 2)
    regreset r : UInt<8>, clock, asAsyncReset(raw), UInt<8>(0h5)
    connect r, tail(add(r, in), 1)
    connect out, tail(add(r, raw), 1)
