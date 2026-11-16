FIRRTL version 6.0.0
circuit DceNodeBoundaries :
  extmodule Gate :
    input TE : UInt<1>
    input E : UInt<1>
    input CK : Clock
    output Q : Clock
    defname = ClockGate
  module DceNodeBoundaries :
    input clock : Clock
    input data : UInt<8>
    input addr : UInt<2>
    input enable : UInt<1>
    input unused : UInt<8>
    output result : UInt<8>
    output memoryResult : UInt<8>
    wire aliasClock : Clock
    connect aliasClock, clock
    wire gatedClock : Clock
    inst gate of Gate
    connect gate.TE, UInt<1>(0)
    connect gate.E, enable
    connect gate.CK, clock
    connect gatedClock, gate.Q
    reg state : UInt<8>, aliasClock
    reg gatedState : UInt<8>, gatedClock
    reg deadState : UInt<8>, clock
    connect state, data
    connect gatedState, data
    connect deadState, xor(data, UInt<8>(1))
    node r_2 = add(data, UInt<8>(2))
    node r_3 = xor(state, UInt<8>(3))
    connect result, xor(r_3, gatedState)
    cmem liveMemory : UInt<8>[4]
    write mport writer = liveMemory[addr], clock
    connect writer, data
    read mport reader = liveMemory[addr], clock
    connect memoryResult, reader
    cmem deadMemory : UInt<8>[4]
    write mport deadWriter = deadMemory[addr], clock
    connect deadWriter, data
    printf(clock, enable, "%d", data) : effect
    stop(clock, UInt<1>(0), 0) : stopped
