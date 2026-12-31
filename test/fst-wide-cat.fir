FIRRTL version 3.3.0
circuit FstWideCat :
  module FstWideCat :
    input a : UInt<64>
    input b : UInt<64>
    input c : UInt<64>
    output top : UInt<64>
    output bottom : UInt<64>

    node _line = cat(a, b, c, b, a, c, a, b)
    node _block = cat(_line, _line, _line, _line, _line, _line, _line, _line)
    node bus = cat(c, _block, _block, _block, _block, _block, _block, _block, _block, a)
    connect top, bits(bus, 32895, 32832)
    connect bottom, bits(bus, 63, 0)
