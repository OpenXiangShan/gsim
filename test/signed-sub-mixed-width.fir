FIRRTL version 6.0.0
circuit SignedSubMixedWidth :
  public module SignedSubMixedWidth :
    input a64 : SInt<64>
    input b8 : SInt<8>
    input b32 : SInt<32>
    input dummy64 : SInt<64>
    input a100 : SInt<100>
    input dummy100 : SInt<100>

    output sub64_8 : SInt<65>
    output sub64_32 : SInt<65>
    output sub8_64 : SInt<65>
    output sub32_64 : SInt<65>
    output sub100_32 : SInt<101>

    wire sel0 : UInt<1>
    connect sel0, UInt<1>(0)

    connect sub64_8, sub(a64, mux(sel0, dummy64, b8))
    connect sub64_32, sub(a64, mux(sel0, dummy64, b32))
    connect sub8_64, sub(mux(sel0, dummy64, b8), a64)
    connect sub32_64, sub(mux(sel0, dummy64, b32), a64)
    connect sub100_32, sub(a100, mux(sel0, dummy100, b32))
