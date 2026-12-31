FIRRTL version 3.3.0
circuit ChainedSyncReset :
  module ChainedSyncReset :
    input clock : Clock
    input clear : UInt<1>
    input req1 : UInt<1>
    input req2 : UInt<1>
    input req_a : UInt<1>
    input data : UInt<16>
    output out_q1 : UInt<1>
    output out_q2 : UInt<1>
    output out_r : UInt<16>
    output out_qc : UInt<1>
    output out_rc : UInt<16>
    output out_qa : UInt<1>
    output out_ra : UInt<16>

    regreset q1 : UInt<1>, clock, clear, UInt<1>(1)
    connect q1, req1
    regreset q2 : UInt<1>, clock, q1, UInt<1>(0)
    connect q2, req2
    regreset r : UInt<16>, clock, q2, UInt<16>(5)
    connect r, data
    connect out_q1, q1
    connect out_q2, q2
    connect out_r, r

    regreset qc : UInt<1>, clock, clear, UInt<1>(0)
    connect qc, UInt<1>(1)
    regreset rc : UInt<16>, clock, qc, UInt<16>(7)
    connect rc, data
    connect out_qc, qc
    connect out_rc, rc

    regreset qa : UInt<1>, clock, clear, UInt<1>(1)
    connect qa, req_a
    regreset ra : UInt<16>, clock, asAsyncReset(qa), UInt<16>(9)
    connect ra, data
    connect out_qa, qa
    connect out_ra, ra
