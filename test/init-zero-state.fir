FIRRTL version 3.3.0
circuit InitZeroState :
  module InitZeroState :
    input clock : Clock
    input d : UInt<64>
    output out0 : UInt<64>
    output out1 : UInt<64>
    output out2 : UInt<64>
    output out3 : UInt<64>
    output out4 : UInt<64>
    output out5 : UInt<64>
    output out6 : UInt<64>
    output out7 : UInt<64>
    output out8 : UInt<64>
    output out9 : UInt<64>
    output out10 : UInt<64>
    output out11 : UInt<64>
    output out12 : UInt<64>
    output out13 : UInt<64>
    output out14 : UInt<64>
    output out15 : UInt<64>

    reg r0 : UInt<64>, clock
    connect r0, d
    connect out0, r0
    reg r1 : UInt<64>, clock
    connect r1, d
    connect out1, r1
    reg r2 : UInt<64>, clock
    connect r2, d
    connect out2, r2
    reg r3 : UInt<64>, clock
    connect r3, d
    connect out3, r3
    reg r4 : UInt<64>, clock
    connect r4, d
    connect out4, r4
    reg r5 : UInt<64>, clock
    connect r5, d
    connect out5, r5
    reg r6 : UInt<64>, clock
    connect r6, d
    connect out6, r6
    reg r7 : UInt<64>, clock
    connect r7, d
    connect out7, r7
    reg r8 : UInt<64>, clock
    connect r8, d
    connect out8, r8
    reg r9 : UInt<64>, clock
    connect r9, d
    connect out9, r9
    reg r10 : UInt<64>, clock
    connect r10, d
    connect out10, r10
    reg r11 : UInt<64>, clock
    connect r11, d
    connect out11, r11
    reg r12 : UInt<64>, clock
    connect r12, d
    connect out12, r12
    reg r13 : UInt<64>, clock
    connect r13, d
    connect out13, r13
    reg r14 : UInt<64>, clock
    connect r14, d
    connect out14, r14
    reg r15 : UInt<64>, clock
    connect r15, d
    connect out15, r15
