FIRRTL version 6.0.0
circuit SignedPadExtend :
  public module SignedPadExtend :
    input x4 : SInt<4>
    input a8 : SInt<8>
    input a32 : SInt<32>
    input dummy12 : SInt<12>
    input dummy64 : SInt<64>
    input zero64 : SInt<64>
    input zero100 : SInt<100>

    output pad12_lt0 : UInt<1>
    output pad12_eq_m1 : UInt<1>
    output pad12_shr : SInt<11>
    output pad12_div2 : SInt<12>
    output pad12_mul2 : SInt<15>
    output pad64_val : SInt<64>
    output pad64_lt0 : UInt<1>
    output pad100_val : SInt<100>
    output pad100_lt0 : UInt<1>

    output alias12_lt0 : UInt<1>
    output alias12_eq_m1 : UInt<1>
    output alias12_shr : SInt<11>
    output alias64_from8 : SInt<64>
    output alias64_from8_lt0 : UInt<1>
    output alias64_from32 : SInt<64>
    output alias64_from32_lt0 : UInt<1>

    connect pad12_lt0, lt(pad(x4, 12), SInt<12>(0))
    connect pad12_eq_m1, eq(pad(x4, 12), SInt<12>(-1))
    connect pad12_shr, shr(pad(x4, 12), 1)
    connect pad12_div2, div(pad(x4, 12), SInt<12>(2))
    connect pad12_mul2, mul(pad(x4, 12), SInt<3>(2))
    connect pad64_val, pad(x4, 64)
    connect pad64_lt0, lt(pad(x4, 64), zero64)
    connect pad100_val, pad(x4, 100)
    connect pad100_lt0, lt(pad(x4, 100), zero100)

    wire sel0 : UInt<1>
    connect sel0, UInt<1>(0)

    wire w12 : SInt<12>
    connect w12, mux(sel0, dummy12, x4)
    connect alias12_lt0, lt(w12, SInt<12>(0))
    connect alias12_eq_m1, eq(w12, SInt<12>(-1))
    connect alias12_shr, shr(w12, 1)

    wire w64_from8 : SInt<64>
    connect w64_from8, mux(sel0, dummy64, a8)
    connect alias64_from8, w64_from8
    connect alias64_from8_lt0, lt(w64_from8, zero64)

    wire w64_from32 : SInt<64>
    connect w64_from32, mux(sel0, dummy64, a32)
    connect alias64_from32, w64_from32
    connect alias64_from32_lt0, lt(w64_from32, zero64)
