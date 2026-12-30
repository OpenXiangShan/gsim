FIRRTL version 3.3.0
circuit AsyncResetConstant :
  module AsyncResetConstant :
    input clock : Clock
    input x : UInt<8>
    output y : UInt<8>

    wire rst : AsyncReset
    connect rst, asAsyncReset(UInt<1>(0))
    regreset q : UInt<8>, clock, rst, UInt<8>(0)
    connect q, x
    connect y, xor(x, pad(asUInt(rst), 8))
