FIRRTL version 4.0.0
circuit ExtModuleVec :
  extmodule VecExtImpl :
    input clock : Clock
    input in1d : UInt<64>[2]
    input in2d : UInt<16>[3][2]
    output out1d : UInt<64>[2]
    output out2d : UInt<16>[3][2]
    output io : { flip bin : UInt<8>[3], bout : UInt<8>[2][2], scalar_out : UInt<32> }
    output vbun : { flip a : UInt<8>, b : UInt<16> }[2]
    defname = VecExtImpl

  public module ExtModuleVec :
    input clock : Clock
    input reset : UInt<1>
    input in1d_0 : UInt<64>
    input in1d_1 : UInt<64>
    input base16 : UInt<16>
    input base8 : UInt<8>
    output y1d_0 : UInt<64>
    output y1d_1 : UInt<64>
    output y2d_0_0 : UInt<16>
    output y2d_0_1 : UInt<16>
    output y2d_0_2 : UInt<16>
    output y2d_1_0 : UInt<16>
    output y2d_1_1 : UInt<16>
    output y2d_1_2 : UInt<16>
    output ybout_0_0 : UInt<8>
    output ybout_0_1 : UInt<8>
    output ybout_1_0 : UInt<8>
    output ybout_1_1 : UInt<8>
    output yscalar : UInt<32>
    output yvbun_0 : UInt<16>
    output yvbun_1 : UInt<16>
    output acc_out : UInt<64>

    inst e of VecExtImpl
    connect e.clock, clock

    connect e.in1d[0], in1d_0
    connect e.in1d[1], in1d_1

    connect e.in2d[0][0], bits(add(base16, UInt<16>(11)), 15, 0)
    connect e.in2d[0][1], bits(add(base16, UInt<16>(23)), 15, 0)
    connect e.in2d[0][2], bits(add(base16, UInt<16>(37)), 15, 0)
    connect e.in2d[1][0], bits(add(base16, UInt<16>(41)), 15, 0)
    connect e.in2d[1][1], bits(add(base16, UInt<16>(53)), 15, 0)
    connect e.in2d[1][2], bits(add(base16, UInt<16>(67)), 15, 0)

    connect e.io.bin[0], bits(add(base8, UInt<8>(3)), 7, 0)
    connect e.io.bin[1], bits(add(base8, UInt<8>(7)), 7, 0)
    connect e.io.bin[2], bits(add(base8, UInt<8>(13)), 7, 0)

    connect e.vbun[0].a, bits(add(base8, UInt<8>(17)), 7, 0)
    connect e.vbun[1].a, bits(add(base8, UInt<8>(29)), 7, 0)

    connect y1d_0, e.out1d[0]
    connect y1d_1, e.out1d[1]

    connect y2d_0_0, e.out2d[0][0]
    connect y2d_0_1, e.out2d[0][1]
    connect y2d_0_2, e.out2d[0][2]
    connect y2d_1_0, e.out2d[1][0]
    connect y2d_1_1, e.out2d[1][1]
    connect y2d_1_2, e.out2d[1][2]

    connect ybout_0_0, e.io.bout[0][0]
    connect ybout_0_1, e.io.bout[0][1]
    connect ybout_1_0, e.io.bout[1][0]
    connect ybout_1_1, e.io.bout[1][1]

    connect yscalar, e.io.scalar_out

    connect yvbun_0, e.vbun[0].b
    connect yvbun_1, e.vbun[1].b

    regreset acc : UInt<64>, clock, reset, UInt<64>(0)
    connect acc, bits(add(acc, xor(e.out1d[0], e.out1d[1])), 63, 0)
    connect acc_out, acc
