FIRRTL version 6.0.0
circuit SignedReductions :
  public module SignedReductions :
    input value : UInt<256>
    output result1 : UInt<3>
    output result8 : UInt<3>
    output result9 : UInt<3>
    output result32 : UInt<3>
    output result64 : UInt<3>
    output result65 : UInt<3>
    output result128 : UInt<3>
    output result129 : UInt<3>
    output result192 : UInt<3>
    output result193 : UInt<3>
    output result256 : UInt<3>
    output unsigned9 : UInt<3>
    output constant8 : UInt<3>
    output constant9 : UInt<3>
    output sum : UInt<3>
    output element : UInt<3>
    output indexed : UInt<1>[2]

    node x1 = asSInt(bits(value, 0, 0))
    connect result1, cat(andr(x1), cat(orr(x1), xorr(x1)))
    node x8 = asSInt(bits(value, 7, 0))
    connect result8, cat(andr(x8), cat(orr(x8), xorr(x8)))
    node x9 = asSInt(bits(value, 8, 0))
    connect result9, cat(andr(x9), cat(orr(x9), xorr(x9)))
    node x32 = asSInt(bits(value, 31, 0))
    connect result32, cat(andr(x32), cat(orr(x32), xorr(x32)))
    node x64 = asSInt(bits(value, 63, 0))
    connect result64, cat(andr(x64), cat(orr(x64), xorr(x64)))
    node x65 = asSInt(bits(value, 64, 0))
    connect result65, cat(andr(x65), cat(orr(x65), xorr(x65)))
    node x128 = asSInt(bits(value, 127, 0))
    connect result128, cat(andr(x128), cat(orr(x128), xorr(x128)))
    node x129 = asSInt(bits(value, 128, 0))
    connect result129, cat(andr(x129), cat(orr(x129), xorr(x129)))
    node x192 = asSInt(bits(value, 191, 0))
    connect result192, cat(andr(x192), cat(orr(x192), xorr(x192)))
    node x193 = asSInt(bits(value, 192, 0))
    connect result193, cat(andr(x193), cat(orr(x193), xorr(x193)))
    node x256 = asSInt(bits(value, 255, 0))
    connect result256, cat(andr(x256), cat(orr(x256), xorr(x256)))
    node u9 = bits(value, 8, 0)
    connect unsigned9, cat(andr(u9), cat(orr(u9), xorr(u9)))
    connect constant8, cat(andr(SInt<8>(-1)), cat(orr(SInt<8>(-1)), xorr(SInt<8>(-1))))
    connect constant9, cat(andr(SInt<9>(-1)), cat(orr(SInt<9>(-1)), xorr(SInt<9>(-1))))

    node sum9 = add(x8, asSInt(bits(value, 15, 8)))
    connect sum, cat(andr(add(x8, asSInt(bits(value, 15, 8)))), cat(orr(add(x8, asSInt(bits(value, 15, 8)))), xorr(sum9)))

    wire elements : SInt<9>[2]
    connect elements[0], x9
    connect elements[1], SInt<9>(-1)
    node select = bits(value, 9, 9)
    connect element, cat(andr(elements[select]), cat(orr(elements[select]), xorr(elements[select])))

    connect indexed[0], UInt<1>(0)
    connect indexed[1], UInt<1>(0)
    connect indexed[xorr(x9)], UInt<1>(1)
