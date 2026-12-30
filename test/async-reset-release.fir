FIRRTL version 4.0.0
circuit AsyncResetRelease :
  public module AsyncResetRelease :
    input clock : Clock
    input reset : UInt<1>
    output p : UInt<2>
    output q : UInt<2>

    regreset pipe : UInt<2>, clock, asAsyncReset(reset), UInt<2>(0h3)
    connect pipe, cat(bits(pipe, 0, 0), UInt<1>(0h0))
    regreset spipe : UInt<2>, clock, reset, UInt<2>(0h3)
    connect spipe, cat(bits(spipe, 0, 0), UInt<1>(0h0))
    connect p, pipe
    connect q, spipe
