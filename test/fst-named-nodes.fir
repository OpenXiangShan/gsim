FIRRTL version 3.3.0
circuit FstNamedNodes :
  module FstNamedNodes :
    input clock : Clock
    input a : UInt<16>
    input b : UInt<16>
    input sa : SInt<12>
    input sb : SInt<12>
    input wr_en : UInt<1>
    input wr_addr : UInt<2>
    input wr_data : UInt<16>
    input rw_en : UInt<1>
    input rw_addr : UInt<2>
    input rw_wdata : UInt<16>
    output narrow_out : UInt<4>
    output split_out : UInt<8>
    output rw_out : UInt<16>

    wire alias1 : UInt<16>
    connect alias1, xor(a, b)
    node alias2 = alias1

    node _tmp1 = xor(a, b)
    node _tmp2 = add(_tmp1, UInt<16>(3))
    node obs_chain = bits(_tmp2, 15, 0)

    node obs_wide = add(a, b)
    connect narrow_out, bits(obs_wide, 3, 0)

    node obs_const = UInt<8>(90)
    node obs_wide_const = UInt<80>(0h123456789abcdef01234)

    reg joined : UInt<256>, clock
    connect joined, cat(pad(a, 128), UInt<128>(37))
    connect split_out, xor(bits(joined, 135, 128), bits(joined, 7, 0))

    node obs_signed = sub(sa, sb)

    cmem _mem : UInt<16>[4]
    when wr_en :
      write mport _w = _mem[wr_addr], clock
      connect _w, wr_data
    when rw_en :
      rdwr mport rw = _mem[rw_addr], clock
      connect rw, rw_wdata
      connect rw_out, rw

    wire empty_vec : UInt<8>[0]
