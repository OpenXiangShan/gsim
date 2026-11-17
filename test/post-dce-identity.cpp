#include "common.h"
#include "SemanticNodeExchange.h"
#include "splitNode.h"

#include <filesystem>
#include <iterator>

Config::Config() {}
Config globalConfig;

bool reserveGeneratedSignalName(const std::string& name, Node* node);
void createSplittedNode(graph& circuit, Node* node, std::set<int>& cuts);
void setComponent(Node* node, NodeComponent* component);
NodeComponent* spaceComp(int width);

int main(int argc, char** argv) {
  Assert(argc == 2, "expected output directory");
  graph circuit;
  circuit.name = "NativeBitSliceIdentity";
  Node clock(NODE_INP), current(NODE_REG_SRC), next(NODE_REG_DST), occupied, unused;
  clock.name = "top$clock";
  clock.semanticPath = {"top", "clock"};
  clock.width = 1;
  current.name = "top$state";
  current.semanticPath = {"top", "state"};
  current.sourceOriginRole = "current";
  current.sourceOwnerId = 17;
  current.width = 16;
  next.name = "top$state$NEXT";
  next.semanticPath = {"top", "state"};
  next.sourceOriginRole = "next";
  next.sourceOwnerId = 23;
  next.width = 16;
  current.bindReg(&next);
  current.clock = next.clock = &clock;
  occupied.name = "top$state$7_0";
  occupied.semanticPath = {"top", "state$7_0"};
  occupied.width = 8;
  unused.name = "top$unused";
  unused.semanticPath = {"top", "unused"};
  unused.width = 8;
  circuit.allNodes = {&clock, &current, &next, &occupied, &unused};
  for (Node* node : circuit.allNodes)
    Assert(reserveGeneratedSignalName(node->name, node), "synthetic name already reserved");
  setComponent(&current, spaceComp(current.width));
  std::set<int> cuts{7, 15};
  createSplittedNode(circuit, &current, cuts);
  current.status = next.status = SPLITTED_NODE;
  Assert(circuit.bitSliceSources.size() == 4, "state pair geometry missing");
  std::set<std::string> names{clock.name, current.name, next.name, occupied.name, unused.name};
  std::set<std::vector<std::string>> paths{clock.identityPath(), current.identityPath(), next.identityPath(),
                                         occupied.identityPath(), unused.identityPath()};
  for (const auto& slice : circuit.bitSliceSources) {
    Assert(slice.parent == &current || slice.parent == &next, "invalid native parent");
    Assert(slice.member->width == 8 && slice.high - slice.low + 1 == 8, "wrong bit geometry");
    Assert(slice.member->clock == &clock, "bit splitting lost clock semantics");
    Assert(slice.member->sourceOwnerId == slice.parent->sourceOwnerId &&
           slice.member->sourceOriginRole == slice.parent->sourceOriginRole,
           "state next slice inherited current source context");
    Assert(slice.member->regNext && slice.member->regNext->regNext == slice.member,
           "split state pair is not reciprocal");
    Assert(names.insert(slice.member->name).second && paths.insert(slice.member->identityPath()).second,
           "bit slice reused an existing name or identity");
    if (slice.parent == &current && slice.low == 0)
      Assert(slice.member->name == "top$state$7_0_0" &&
             slice.member->identityPath() == std::vector<std::string>({"top", "state$7_0_0"}),
             "collision changed the original identity instead of the new child");
  }
  const auto snapshot = SemanticNodeSnapshot::capture(circuit);
  Assert(!snapshot.nodes.count(current.id) && !snapshot.nodes.count(next.id), "retired split parent exported");
  Assert(snapshot.nodes.count(unused.id), "export performed implicit DCE on an unused named Node");
  for (const auto& slice : circuit.bitSliceSources)
    Assert(snapshot.nodes.count(slice.member->id), "new bit slice missing from inventory");
  SemanticNodeExchange exported(circuit, argv[1], "snapshot", "",
      {"splitNodes", "SplitNodes#0", "UsedBits", "SplitNodes", false});
  exported.finishSnapshot("SplitNodes");

  // Native partial assignments have positional null branches. Dump two
  // ordered writers to make both absent-arm directions observable.
  graph partial;
  partial.name = "PartialAssignments";
  Node c0(NODE_INP), c1(NODE_INP), a(NODE_INP), b(NODE_INP), destination;
  const std::vector<std::pair<Node*, std::string>> named = {
      {&c0, "c0"}, {&c1, "c1"}, {&a, "a"}, {&b, "b"}, {&destination, "destination"}};
  for (const auto& [node, name] : named) {
    node->name = name;
    node->semanticPath = {"PartialAssignments", name};
    node->width = node == &c0 || node == &c1 ? 1 : 8;
    partial.allNodes.push_back(node);
  }
  ENode* trueOnly = new ENode(OP_WHEN);
  trueOnly->width = 8;
  trueOnly->child = {new ENode(&c0), new ENode(&a), nullptr};
  ENode* falseOnly = new ENode(OP_WHEN);
  falseOnly->width = 8;
  falseOnly->child = {new ENode(&c1), nullptr, new ENode(&b)};
  destination.assignTree = {new ExpTree(trueOnly, &destination), new ExpTree(falseOnly, &destination)};

  Node state(NODE_REG_SRC), stateNext(NODE_REG_DST), storage(NODE_MEMORY),
      reader(NODE_READER), writer(NODE_WRITER), effect(NODE_SPECIAL), external(NODE_EXT);
  const std::vector<std::pair<Node*, std::string>> functional = {
      {&state, "state"}, {&stateNext, "stateNext"}, {&storage, "storage"},
      {&reader, "reader"}, {&writer, "writer"}, {&effect, "effect"}, {&external, "external"}};
  for (const auto& [node, name] : functional) {
    node->name = name;
    node->semanticPath = {"PartialAssignments", name};
    node->width = 9;
    partial.allNodes.push_back(node);
  }
  c0.isClock = true;
  state.bindReg(&stateNext);
  state.sign = true;
  state.reset = ASYRESET;
  state.asReset = NODE_ALL_RESET;
  state.clock = stateNext.clock = &c0;
  state.regSplit = false;
  state.usedBit = 5;
  state.order = 37;
  state.orderInSuper = 3;
  ENode* literal = new ENode(OP_INT);
  literal->width = 9;
  literal->sign = true;
  literal->usedBit = 7;
  literal->strVal = "h1xz";
  literal->values = {9, 4};
  ENode* reset = new ENode(OP_RESET);
  reset->width = 9;
  reset->reset = ASYRESET;
  reset->child = {new ENode(&c1), literal};
  state.resetTree = new ExpTree(reset, &state);
  state.resetCond = new ExpTree(new ENode(&c1), &state);
  state.resetVal = new ExpTree(literal, &state);
  state.valTree = new ExpTree(new ENode(&stateNext), &state);
  state.assignTree = {state.valTree, nullptr};
  storage.set_memory(16, 1, 2);
  storage.extraInfo = "old";
  storage.member = {&reader, nullptr, &writer};
  partial.memory.push_back(&storage);
  reader.parent = writer.parent = &storage;
  reader.clock = writer.clock = &c0;
  ENode* read = new ENode(OP_READ_MEM);
  read->width = 9;
  read->memoryNode = &storage;
  read->child = {new ENode(&a)};
  reader.memTree = new ExpTree(read, &reader);
  reader.assignTree = {reader.memTree};
  ENode* write = new ENode(OP_WRITE_MEM);
  write->width = 9;
  write->memoryNode = &storage;
  write->child = {new ENode(&a), new ENode(&b)};
  writer.memTree = new ExpTree(write, &writer);
  writer.assignTree = {writer.memTree};
  ENode* print = new ENode(OP_PRINTF);
  print->width = 0;
  print->strVal = "payload=%x\\n\"";
  print->child = {new ENode(&c0), new ENode(&b)};
  effect.clock = &c0;
  effect.assignTree = {new ExpTree(print, &effect)};
  external.clock = &c0;
  external.extraInfo = "NativeDpi";
  external.params = {{true, "7"}, {false, "x\\z\""}};
  external.externalPorts = {&c0, nullptr, &b};
  // An explicit scheduling list must not hide unused live named boundaries.
  partial.sortedSuper = {new SuperNode(&destination)};
  globalConfig.OutputDir = argv[1];
  globalConfig.DumpGraphJson = true;
  globalConfig.DumpAssignTree = true;
  partial.dump("partial");
  return 0;
}
