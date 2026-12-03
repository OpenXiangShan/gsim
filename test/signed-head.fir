FIRRTL version 6.0.0
circuit SignedHead :
  public module SignedHead :
    input value : SInt<16>
    output result : UInt<8>

    connect result, head(value, 8)
