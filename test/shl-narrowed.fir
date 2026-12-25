FIRRTL version 3.3.0
circuit ShlNarrowed :
  module ShlNarrowed :
    input x : UInt<9>
    input w : UInt<3>
    output constant_operand : UInt<1>
    output input_operand : UInt<2>
    output large_amount : UInt<4>
    output partly_used : UInt<8>

    node a = shl(UInt<1>(0h0), 6)
    node b = or(a, x)
    node c = bits(b, 0, 0)
    connect constant_operand, c

    node d = shl(w, 6)
    node e = xor(d, x)
    node f = bits(e, 1, 0)
    connect input_operand, f

    node g = shl(add(w, x), 40)
    node h = or(g, x)
    node i = bits(h, 3, 0)
    connect large_amount, i

    node j = shl(w, 6)
    node k = xor(j, x)
    node l = bits(k, 7, 0)
    connect partly_used, l
