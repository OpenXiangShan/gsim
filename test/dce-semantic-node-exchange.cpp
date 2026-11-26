#include "common.h"
#include "SemanticNodeExchange.h"

#include <filesystem>
#include <functional>
#include <iterator>
#include <stdexcept>

Config::Config() {}
Config globalConfig;

namespace {

const SemanticNodeExchangePass dce{"removeDeadNodes", "RemoveDeadNodes#0", "InferAllWidth", "RemoveDeadNodes0", true};
const SemanticNodeExchangePass preparation{"preparation", "PostSplitPreparation#0", "SplitArray", "InferAllWidth", false};

void named(Node& node, const std::string& name) {
  node.name = name;
  node.semanticPath = {name};
  node.width = 8;
}

std::string read(const std::filesystem::path& path) {
  std::ifstream input(path);
  if (!input) throw std::runtime_error("Missing artifact: " + path.string());
  return std::string((std::istreambuf_iterator<char>(input)), {});
}

void install(graph& circuit, const std::vector<Node*>& nodes) {
  circuit.allNodes = nodes;
  std::set<SuperNode*> supers;
  for (Node* node : nodes) {
    if (node->type == NODE_MEMORY) continue;
    node->constructSuperNode();
    if (supers.insert(node->super).second) circuit.sortedSuper.push_back(node->super);
    node->updateConnect();
  }
}

void nativeDce(const std::filesystem::path& directory) {
  graph circuit;
  circuit.name = "DceSynthetic";
  Node input(NODE_INP), clock(NODE_INP), unused(NODE_INP), alias;
  Node output(NODE_OUT), state(NODE_REG_SRC), next(NODE_REG_DST), resetInput(NODE_INP);
  Node deadState(NODE_REG_SRC), deadNext(NODE_REG_DST), r2, r3;
  Node memory(NODE_MEMORY), reader(NODE_READER), writer(NODE_WRITER);
  Node deadMemory(NODE_MEMORY), deadWriter(NODE_WRITER), special(NODE_SPECIAL), index, unsupported;
  std::vector<Node*> nodes{&input, &clock, &unused, &alias, &output, &state, &next, &resetInput,
                           &deadState, &deadNext, &r2, &r3, &memory, &reader, &writer,
                           &deadMemory, &deadWriter, &special, &index, &unsupported};
  for (Node* node : nodes) named(*node, "n" + std::to_string(node->id));
  named(r2, "r_2");
  named(r3, "r_3");
  clock.isClock = alias.isClock = true;
  clock.width = alias.width = 1;
  alias.assignTree = {new ExpTree(new ENode(&clock), &alias)};
  state.bindReg(&next);
  state.clock = next.clock = &alias;
  state.assignTree = {new ExpTree(new ENode(&next), &state)};
  next.assignTree = {new ExpTree(new ENode(&input), &next)};
  ENode* reset = new ENode(OP_RESET);
  reset->child = {new ENode(&resetInput), new ENode(&input)};
  state.resetTree = new ExpTree(reset, &state);
  deadState.bindReg(&deadNext);
  deadState.assignTree = {new ExpTree(new ENode(&deadNext), &deadState)};
  deadNext.assignTree = {new ExpTree(new ENode(&input), &deadNext)};
  r2.assignTree = {new ExpTree(new ENode(&input), &r2)};
  index.assignTree = {new ExpTree(new ENode(&input), &index)};
  r3.dimension = {4};
  ENode* lvalue = new ENode(&r3);
  ENode* dynamicIndex = new ENode(OP_INDEX);
  dynamicIndex->child = {new ENode(&index)};
  lvalue->child = {dynamicIndex};
  r3.assignTree = {new ExpTree(new ENode(&state), lvalue)};
  ENode* result = new ENode(OP_XOR);
  result->child = {new ENode(&r3), new ENode(&reader)};
  output.assignTree = {new ExpTree(result, &output)};
  memory.set_memory(4, 0, 1);
  memory.add_member(&reader);
  memory.add_member(&writer);
  ENode* readMemory = new ENode(OP_READ_MEM);
  readMemory->memoryNode = &memory;
  readMemory->child = {new ENode(&index)};
  reader.assignTree = {new ExpTree(readMemory, &reader)};
  ENode* writeMemory = new ENode(OP_WRITE_MEM);
  writeMemory->memoryNode = &memory;
  writeMemory->child = {new ENode(&index), new ENode(&input)};
  writer.assignTree = {new ExpTree(writeMemory, &writer)};
  deadMemory.set_memory(4, 0, 1);
  deadMemory.add_member(&deadWriter);
  ENode* deadWrite = writeMemory->dup();
  deadWrite->memoryNode = &deadMemory;
  deadWriter.assignTree = {new ExpTree(deadWrite, &deadWriter)};
  ENode* effect = new ENode(OP_PRINTF);
  effect->child = {new ENode(&input)};
  special.assignTree = {new ExpTree(effect, &special)};
  unsupported.assignTree = {new ExpTree(new ENode(static_cast<OPType>(63)), &unsupported)};
  circuit.output = {&output};
  circuit.specialNodes = {&special};
  circuit.regsrc = {&state, &deadState};
  circuit.memory = {&memory, &deadMemory};
  install(circuit, nodes);
  const auto before = SemanticNodeSnapshot::capture(circuit);
  SemanticNodeExchange trace(circuit, (directory / "native").string(), "trace", "", dce);
  circuit.semanticNodeExchange = &trace;
  circuit.removeDeadNodes();
  trace.finishPass();
  circuit.semanticNodeExchange = nullptr;
  const auto after = SemanticNodeSnapshot::capture(circuit);
  for (Node* dead : {&deadState, &deadNext, &r2, &deadMemory, &deadWriter, &unsupported})
    Assert(dead->status == DEAD_NODE && !after.nodes.count(dead->id), "unobservable Node survived");
  for (Node* live : {&unused, &alias, &state, &next, &index, &reader, &writer, &memory, &special, &r3})
    Assert(after.nodes.count(live->id) && after.nodes.at(live->id) == before.nodes.at(live->id), "live identity changed");
  for (const auto& category : after.coverage) Assert(category.second.complete, "DCE introduced an unresolved reference");
  const auto journal = read(directory / "native/evolution.tsv");
  for (const char* reason : {"live_clock_dependency", "live_state_next", "live_state_reset_dependency",
                            "unobservable_state_family", "memory_without_live_ports", "no_observable_demand"})
    Assert(journal.find(reason) != std::string::npos, "native DCE reason missing: %s", reason);
  circuit.removeDeadNodes();
  const auto again = SemanticNodeSnapshot::capture(circuit);
  Assert(after.nodes == again.nodes && after.connections == again.connections, "DCE is not idempotent");
}

void rejectedChanges(const std::filesystem::path& directory) {
  for (int mutation = 0; mutation != 4; ++mutation) {
    graph circuit;
    circuit.name = "RejectedDce";
    Node live, added;
    named(live, "r_3");
    named(added, "added");
    circuit.allNodes = {&live};
    const auto path = directory / ("reject-" + std::to_string(mutation));
    std::filesystem::create_directories(path);
    std::ofstream(path / "evolution.tsv") << "stale completion from an earlier run\n";
    SemanticNodeExchange trace(circuit, path.string(), "trace", "", dce);
    if (mutation == 0) live.name = "r_2";
    if (mutation == 1) circuit.allNodes.push_back(&added);
    if (mutation == 2) live.status = DEAD_NODE;
    if (mutation == 3) trace.erase(&live, "no_observable_demand");
    bool rejected = false;
    try { trace.commitPass(); trace.finishPass(); }
    catch (const std::logic_error&) { rejected = true; }
    Assert(rejected, "invalid DCE mutation was accepted");
    Assert(!std::filesystem::exists(path / "evolution.tsv"), "rejected transaction claims completion");
  }
}

void retiredClock(const std::filesystem::path& directory) {
  graph circuit;
  circuit.name = "RetiredClock";
  Node clock, current(NODE_REG_SRC), next(NODE_REG_DST);
  for (Node* node : {&clock, &current, &next}) named(*node, "c" + std::to_string(node->id));
  current.clock = next.clock = &clock;
  current.bindReg(&next);
  current.status = next.status = CONSTANT_NODE;
  install(circuit, {&clock});
  // ConstantAnalysis removes these constants from scheduling but keeps them
  // in the public boundary inventory to represent their source identities.
  circuit.allNodes = {&current, &next, &clock};
  const auto path = directory / "retired-clock";
  SemanticNodeExchange trace(circuit, path.string(), "trace", "", dce);
  circuit.semanticNodeExchange = &trace;
  circuit.removeDeadNodes();
  trace.finishPass();
  const auto after = SemanticNodeSnapshot::capture(circuit);
  const auto& coverage = after.coverage.at("dependency");
  Assert(!coverage.complete && coverage.unresolved == 2 && coverage.resolved == 0,
         "DCE must capture both surviving constant clock references as unresolved");
  const auto journal = read(path / "evolution.tsv");
  Assert(journal.find("\treplace\tno_observable_demand\t") != std::string::npos &&
         journal.find("native_reference_outside_live_inventory") != std::string::npos,
         "DCE trace lost the retired clock transition");
}

// Interpret native state/event dependencies independently of DCE's prev graph.
// This checks the native IR contract; GSIM's cycle backend has already lowered
// the gate into the next expression and is not a general multi-clock simulator.
void clockOracle() {
  graph circuit;
  circuit.name = "ClockOracle";
  Node clock(NODE_INP), enable(NODE_INP), data(NODE_INP), alias, gate;
  Node state(NODE_REG_SRC), next(NODE_REG_DST), output(NODE_OUT);
  std::vector<Node*> nodes{&clock, &enable, &data, &alias, &gate, &state, &next, &output};
  for (Node* node : nodes) named(*node, "c" + std::to_string(node->id));
  alias.assignTree = {new ExpTree(new ENode(&clock), &alias)};
  ENode* mux = new ENode(OP_MUX);
  mux->child = {new ENode(&enable), new ENode(&alias), allocIntEnode(1, "0")};
  gate.assignTree = {new ExpTree(mux, &gate)};
  state.bindReg(&next);
  state.clock = next.clock = &gate;
  state.assignTree = {new ExpTree(new ENode(&next), &state)};
  ENode* update = new ENode(OP_WHEN);
  update->child = {new ENode(&enable), new ENode(&data), nullptr};
  next.assignTree = {new ExpTree(update, &next)};
  output.assignTree = {new ExpTree(new ENode(&state), &output)};
  circuit.regsrc = {&state};
  circuit.output = {&output};
  install(circuit, nodes);
  const auto simulate = [&]() {
    std::map<Node*, int> values{{&state, 0}};
    std::function<int(const ENode*)> expression;
    std::function<int(Node*)> value = [&](Node* node) {
      if (node->status == DEAD_NODE) throw std::logic_error("observable native event references a dead Node");
      const auto known = values.find(node);
      if (known != values.end()) return known->second;
      Assert(node->assignTree.size() == 1, "oracle requires one assignment");
      return expression(node->assignTree.front()->getRoot());
    };
    expression = [&](const ENode* node) -> int {
      if (!node) return values.at(&state);
      if (node->nodePtr) return value(node->nodePtr);
      if (node->opType == OP_INT) return std::stoi(node->strVal);
      if (node->opType == OP_WHEN || node->opType == OP_MUX)
        return expression(node->child[0]) ? expression(node->child[1]) : expression(node->child[2]);
      throw std::logic_error("unsupported independent oracle operation");
    };
    std::vector<int> result;
    for (int cycle = 0; cycle != 8; ++cycle) {
      values[&clock] = 1;
      values[&enable] = cycle % 3 != 0;
      values[&data] = cycle * 17 + 3;
      if (value(state.clock)) values[&state] = value(&next);
      result.push_back(value(&output));
    }
    return result;
  };
  const std::vector<int> expected{0, 20, 37, 37, 71, 88, 88, 122};
  Assert(simulate() == expected, "native pre-DCE event oracle disagrees with explicit sequence");
  circuit.removeDeadNodes();
  Assert(simulate() == expected, "DCE changed native clock/gated-state observations");
  // The old missing-clock traversal retires gate/alias. That is an invalid
  // native state/event graph even though a lowered cycle backend may not read it.
  gate.status = DEAD_NODE;
  bool missingClockRejected = false;
  try { (void)simulate(); }
  catch (const std::logic_error&) { missingClockRejected = true; }
  Assert(missingClockRejected, "oracle failed to observe the missing native clock dependency");
}

void staticPreparation(const std::filesystem::path& directory) {
  graph circuit;
  circuit.name = "Preparation";
  Node first(NODE_INP), second(NODE_INP), result(NODE_OUT);
  for (Node* node : {&first, &second, &result}) named(*node, "p" + std::to_string(node->id));
  ENode* concat = new ENode(OP_CAT);
  concat->child = {new ENode(&first), new ENode(&second)};
  result.assignTree = {new ExpTree(concat, &result)};
  circuit.allNodes = {&first, &second, &result};
  SemanticNodeExchange bridge(circuit, (directory / "preparation").string(), "preparation", "", preparation);
  result.assignTree.front()->setRoot(new ENode(&second));
  bridge.finishPreparation();
  const auto summary = read(directory / "preparation/summary.json");
  Assert(summary.find("\"connectionsRemoved\":1") != std::string::npos, "preparation connection delta missing");
  Assert(!std::filesystem::exists(directory / "preparation/evolution.tsv"), "static bridge invented evolution");
  SemanticNodeExchange rejected(circuit, (directory / "preparation-rejected").string(), "preparation", "", preparation);
  result.name = "renamed";
  bool failed = false;
  try { rejected.finishPreparation(); }
  catch (const std::logic_error&) { failed = true; }
  Assert(failed && !std::filesystem::exists(directory / "preparation-rejected/summary.json"), "preparation identity change accepted");
}

void emptyDce(const std::filesystem::path& directory) {
  graph circuit;
  circuit.name = "EmptyDce";
  SemanticNodeExchange trace(circuit, (directory / "empty").string(), "trace", "", dce);
  circuit.semanticNodeExchange = &trace;
  circuit.removeDeadNodes();
  trace.finishPass();
  Assert(read(directory / "empty/evolution.tsv").find("\"eventCount\":0") != std::string::npos,
         "empty DCE invented a change");
}

} // namespace

int main(int argc, char** argv) {
  Assert(argc == 2, "expected output directory");
  const std::filesystem::path directory(argv[1]);
  nativeDce(directory);
  retiredClock(directory);
  clockOracle();
  rejectedChanges(directory);
  staticPreparation(directory);
  emptyDce(directory);
  return 0;
}
