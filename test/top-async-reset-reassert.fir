FIRRTL version 3.3.0
circuit TopAsyncResetReassert :
  module TopAsyncResetReassert :
    input clock : Clock
    input rst : AsyncReset
    input data : UInt<16>
    output out_async : UInt<16>
    output out_sync : UInt<16>
    output out_rst : UInt<1>

    regreset r_async : UInt<16>, clock, rst, UInt<16>(2)
    connect r_async, data
    regreset r_sync : UInt<16>, clock, asUInt(rst), UInt<16>(5)
    connect r_sync, data
    connect out_async, r_async
    connect out_sync, r_sync
    connect out_rst, asUInt(rst)
