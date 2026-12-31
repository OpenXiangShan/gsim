FIRRTL version 3.3.0
circuit RegDrivenReset :
  module RegDrivenReset :
    input clock : Clock
    input clear : UInt<1>
    input req_sync : UInt<1>
    input req_async : UInt<1>
    input data : UInt<16>
    output out_sync : UInt<16>
    output out_async : UInt<16>

    regreset q_sync : UInt<1>, clock, clear, UInt<1>(0)
    connect q_sync, req_sync
    regreset r_sync : UInt<16>, clock, q_sync, UInt<16>(1)
    connect r_sync, data
    connect out_sync, r_sync

    regreset q_async : UInt<1>, clock, clear, UInt<1>(0)
    connect q_async, req_async
    regreset r_async : UInt<16>, clock, asAsyncReset(q_async), UInt<16>(2)
    connect r_async, data
    connect out_async, r_async
