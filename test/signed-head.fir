FIRRTL version 6.0.0
circuit SignedHead :
  public module SignedHead :
    input x16 : SInt<16>
    input x12 : SInt<12>
    input x100 : SInt<100>
    output h16_8 : UInt<8>
    output h16_4 : UInt<4>
    output h12_4 : UInt<4>
    output h12_8_pad16 : UInt<16>
    output h100_8 : UInt<8>
    output h100_70 : UInt<70>

    connect h16_8, head(x16, 8)
    connect h16_4, head(x16, 4)
    connect h12_4, head(x12, 4)
    connect h12_8_pad16, pad(head(x12, 8), 16)
    connect h100_8, head(x100, 8)
    connect h100_70, head(x100, 70)
