FIRRTL version 6.0.0
circuit SignedShrOvershift :
  public module SignedShrOvershift :
    input value : SInt<8>
    input wide : SInt<64>
    input wide100 : SInt<100>
    input unsigned_in : UInt<8>
    output below : SInt<1>
    output at : SInt<1>
    output beyond : SInt<1>
    output extended : SInt<8>
    output wide_at : SInt<1>
    output wide_beyond : SInt<1>
    output wide100_at : SInt<1>
    output wide100_beyond : SInt<1>
    output nested : SInt<1>
    output element : SInt<1>
    output indexed : UInt<1>[2]
    output constant_at : SInt<1>
    output constant_beyond : SInt<1>
    output unsigned_at : UInt<1>
    output unsigned_beyond : UInt<1>
    output unsigned_cat : UInt<8>
    output split : UInt<4>[20]
    output split_low : UInt<8>[20]

    wire negative : SInt<8>
    connect negative, SInt<8>(-5)
    connect below, shr(value, 7)
    connect at, shr(value, 8)
    connect beyond, shr(value, 11)
    connect extended, pad(shr(value, 8), 8)
    connect wide_at, shr(wide, 64)
    connect wide_beyond, shr(wide, 67)
    connect wide100_at, shr(wide100, 100)
    connect wide100_beyond, shr(wide100, 300)
    connect nested, shr(shr(sub(value, SInt<8>(1)), 5), 9)
    wire elements : SInt<8>[2]
    connect elements[0], value
    connect elements[1], SInt<8>(-1)
    connect element, shr(elements[bits(unsigned_in, 0, 0)], 11)
    connect indexed[0], UInt<1>(0)
    connect indexed[1], UInt<1>(0)
    connect indexed[bits(shr(wide, 67), 0, 0)], UInt<1>(1)
    connect constant_at, shr(SInt<8>(-1), 8)
    connect constant_beyond, shr(negative, 11)
    connect unsigned_at, shr(unsigned_in, 8)
    connect unsigned_beyond, shr(unsigned_in, 11)
    connect unsigned_cat, cat(shr(unsigned_in, 11), unsigned_in)

    node joined = cat(bits(shr(value, 11), 0, 0), unsigned_in)
    connect split[0], cat(bits(joined, 8, 8), UInt<3>(0))
    connect split_low[0], xor(bits(joined, 7, 0), UInt<8>(0))
    connect split[1], cat(bits(joined, 8, 8), UInt<3>(1))
    connect split_low[1], xor(bits(joined, 7, 0), UInt<8>(1))
    connect split[2], cat(bits(joined, 8, 8), UInt<3>(2))
    connect split_low[2], xor(bits(joined, 7, 0), UInt<8>(2))
    connect split[3], cat(bits(joined, 8, 8), UInt<3>(3))
    connect split_low[3], xor(bits(joined, 7, 0), UInt<8>(3))
    connect split[4], cat(bits(joined, 8, 8), UInt<3>(4))
    connect split_low[4], xor(bits(joined, 7, 0), UInt<8>(4))
    connect split[5], cat(bits(joined, 8, 8), UInt<3>(5))
    connect split_low[5], xor(bits(joined, 7, 0), UInt<8>(5))
    connect split[6], cat(bits(joined, 8, 8), UInt<3>(6))
    connect split_low[6], xor(bits(joined, 7, 0), UInt<8>(6))
    connect split[7], cat(bits(joined, 8, 8), UInt<3>(7))
    connect split_low[7], xor(bits(joined, 7, 0), UInt<8>(7))
    connect split[8], cat(bits(joined, 8, 8), UInt<3>(0))
    connect split_low[8], xor(bits(joined, 7, 0), UInt<8>(8))
    connect split[9], cat(bits(joined, 8, 8), UInt<3>(1))
    connect split_low[9], xor(bits(joined, 7, 0), UInt<8>(9))
    connect split[10], cat(bits(joined, 8, 8), UInt<3>(2))
    connect split_low[10], xor(bits(joined, 7, 0), UInt<8>(10))
    connect split[11], cat(bits(joined, 8, 8), UInt<3>(3))
    connect split_low[11], xor(bits(joined, 7, 0), UInt<8>(11))
    connect split[12], cat(bits(joined, 8, 8), UInt<3>(4))
    connect split_low[12], xor(bits(joined, 7, 0), UInt<8>(12))
    connect split[13], cat(bits(joined, 8, 8), UInt<3>(5))
    connect split_low[13], xor(bits(joined, 7, 0), UInt<8>(13))
    connect split[14], cat(bits(joined, 8, 8), UInt<3>(6))
    connect split_low[14], xor(bits(joined, 7, 0), UInt<8>(14))
    connect split[15], cat(bits(joined, 8, 8), UInt<3>(7))
    connect split_low[15], xor(bits(joined, 7, 0), UInt<8>(15))
    connect split[16], cat(bits(joined, 8, 8), UInt<3>(0))
    connect split_low[16], xor(bits(joined, 7, 0), UInt<8>(16))
    connect split[17], cat(bits(joined, 8, 8), UInt<3>(1))
    connect split_low[17], xor(bits(joined, 7, 0), UInt<8>(17))
    connect split[18], cat(bits(joined, 8, 8), UInt<3>(2))
    connect split_low[18], xor(bits(joined, 7, 0), UInt<8>(18))
    connect split[19], cat(bits(joined, 8, 8), UInt<3>(3))
    connect split_low[19], xor(bits(joined, 7, 0), UInt<8>(19))
