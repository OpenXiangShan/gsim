FIRRTL version 3.3.0
circuit FstModuleIo :
  module Child :
    input in_a : UInt<8>
    input _hidden_in : UInt<8>
    output out_y : UInt<8>

    node internal_dead = add(in_a, UInt<8>(1))
    node alias_internal = in_a
    connect out_y, xor(in_a, _hidden_in)

  module FstModuleIo :
    input clock : Clock
    input a : UInt<8>
    input b : UInt<8>
    output y : UInt<8>

    inst child of Child
    connect child.in_a, a
    connect child._hidden_in, b
    connect y, child.out_y
