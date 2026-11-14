FIRRTL version 6.0.0
circuit DumpSemanticLineage :
  module Child :
    input clock : Clock
    input values : {data : UInt<8>[2]}[1]
    output result : UInt<8>
    reg state : UInt<8>[1][2], clock
    connect state[0][0], values[0].data[0]
    connect state[1][0], values[0].data[1]
    when eq(values[0].data[0], UInt<8>(0)) :
      connect state[0][0], values[0].data[1]
    connect result, xor(state[0][0], state[1][0])
  module DumpSemanticLineage :
    input clock : Clock
    input a : UInt<8>
    output result : UInt<8>
    wire bundle : {data : UInt<8>[2], data_0 : UInt<8>}
    connect bundle.data[0], a
    connect bundle.data[1], UInt<8>(7)
    connect bundle.data_0, UInt<8>(3)
    inst child of Child
    connect child.clock, clock
    connect child.values[0].data, bundle.data
    connect result, xor(child.result, bundle.data_0)
    printf(clock, UInt<1>(1), "%d", a) : trace
    assert(clock, UInt<1>(1), UInt<1>(1), "ok") : check
    stop(clock, UInt<1>(0), 0) : done
    wire collisionResult : UInt<8>
    wire r : UInt<8>[4]
    wire r_3 : UInt<8>
    wire r_3_0 : UInt<8>
    wire overlap : UInt<8>[2][2]
    wire overlap_0 : UInt<8>[2]
    reg collide : UInt<8>[2], clock
    wire collide_0 : UInt<8>
    wire collide_0_0 : UInt<8>
    connect r[0], a
    connect r[1], UInt<8>(1)
    connect r[2], UInt<8>(2)
    connect r[3], UInt<8>(3)
    connect r_3, UInt<8>(4)
    connect r_3_0, UInt<8>(5)
    connect overlap[0][0], a
    connect overlap[0][1], UInt<8>(6)
    connect overlap[1][0], UInt<8>(7)
    connect overlap[1][1], UInt<8>(8)
    connect overlap_0[0], UInt<8>(9)
    connect overlap_0[1], UInt<8>(10)
    connect collide[0], a
    connect collide[1], UInt<8>(11)
    connect collide_0, UInt<8>(12)
    connect collide_0_0, UInt<8>(13)
    connect collisionResult, xor(xor(xor(r[3], r_3), r_3_0), xor(xor(overlap[0][0], overlap_0[0]), xor(xor(collide[0], collide_0), collide_0_0)))
