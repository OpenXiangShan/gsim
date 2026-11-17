FIRRTL version 6.0.0
circuit PostDceZeroWidth :
  module PostDceZeroWidth :
    input a : UInt<256>
    input b : UInt<256>
    output low : UInt<128>
    output high : UInt<128>
    node wide = xor(a, b)
    node unusedHigh = bits(wide, 255, 128)
    node combined = cat(unusedHigh, bits(wide, 127, 0))
    connect low, bits(combined, 127, 0)
    connect high, bits(wide, 255, 128)
