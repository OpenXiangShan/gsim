FIRRTL version 3.3.0
circuit VariadicCat :
  module VariadicCat :
    input a : UInt<4>
    input b : UInt<4>
    input c : UInt<4>
    input d : UInt<4>
    input s : SInt<5>
    input x : UInt<128>
    output nested : UInt<16>
    output folded : UInt<12>
    output mixed : UInt<18>
    output signedBits : UInt<16>
    output wide : UInt<264>
    output sparse : UInt<264>
    output nonzeroPrefix : UInt<69>
    output truncated : UInt<10>
    output single : UInt<3>
    output matched : UInt<1>
    output shifted : UInt<1>
    output adjacent : UInt<1>
    output overlapping : UInt<1>
    output upper : UInt<24>
    output middle : UInt<128>
    output lower : UInt<128>
    output restored : UInt<276>

    connect nested, cat(cat(a, b), UInt<0>(0), cat(c, d))
    connect folded, cat(UInt<4>(0ha), add(UInt<3>(4), UInt<3>(7)), UInt<4>(0hc))
    connect mixed, cat(UInt<1>(0), a, UInt<3>(5), UInt<2>(2), b, UInt<4>(0))
    connect signedBits, cat(a, s, SInt<3>(-2), d)
    connect wide, cat(UInt<4>(9), UInt<4>(13), pad(a, 256))
    connect sparse, cat(UInt<4>(1), UInt<256>(0), a)
    connect nonzeroPrefix, cat(UInt<32>(0hfedcba98), UInt<32>(0h76543210), UInt<1>(1), a)
    node narrow = cat(a, b, c, d)
    connect truncated, bits(narrow, 9, 0)
    node discarded = cat(a, b, d)
    connect single, bits(cat(discarded, b, c), 2, 0)

    node match4 = eq(cat(a, b, c, d), UInt<16>(0habcd))
    node matchShift = eq(cat(shl(a, 1), pad(b, 6), c, d), UInt<19>(0h50bcd))
    node matchOr = eq(or(shl(a, 4), b), UInt<8>(0hab))
    node overlapOr = eq(or(shl(a, 2), b), UInt<6>(0h2b))
    connect matched, match4
    connect shifted, matchShift
    connect adjacent, matchOr
    connect overlapping, overlapOr

    node joined = cat(a, x, b, shl(c, 4), d, shl(x, 4))
    connect upper, bits(joined, 279, 256)
    connect middle, bits(joined, 255, 128)
    connect lower, bits(joined, 127, 0)
    connect restored, cat(UInt<4>(13), bits(joined, 279, 8))
