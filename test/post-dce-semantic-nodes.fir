FIRRTL version 6.0.0
circuit PostDceSemanticNodes :
  module PostDceSemanticNodes :
    input clock : Clock
    input a : UInt<256>
    input b : UInt<256>
    output low : UInt<128>
    output high : UInt<128>
    output regLow : UInt<128>
    output regHigh : UInt<128>
    output collision : UInt<128>
    node wide = xor(a, b)
    node collisionSeed = bits(a, 127, 0)
    node condition = eq(a, b)
    node selected = mux(condition, wide, wide)
    reg state : UInt<256>, clock
    connect state, selected
    connect low, bits(selected, 127, 0)
    connect high, bits(selected, 255, 128)
    connect regLow, bits(state, 127, 0)
    connect regHigh, bits(state, 255, 128)
    connect collision, collisionSeed
