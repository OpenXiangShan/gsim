#include "common.h"
#include "SemanticNodeExchange.h"

#include <filesystem>
#include <iterator>
#include <stdexcept>

Config::Config() {}
Config globalConfig;

namespace {

void named(Node& node, const std::string& name) {
  node.name = name;
  node.semanticPath = {name};
  node.width = 8;
}

bool has(const SemanticNodeSnapshot& snapshot, Node& source, Node& target, const std::string& kind) {
  return snapshot.connections.count({source.id, target.id, kind, "resolved", {}, {}});
}

std::string read(const std::filesystem::path& path) {
  std::ifstream input(path);
  if (!input) throw std::runtime_error("Missing exchange artifact: " + path.string());
  return std::string((std::istreambuf_iterator<char>(input)), {});
}

} // namespace

int main(int argc, char** argv) {
  Assert(argc == 2, "expected output directory");
  const std::filesystem::path directory(argv[1]);
  graph circuit;
  circuit.name = "PublicExchange";
  Node input(NODE_INP), array, output(NODE_OUT), state(NODE_REG_SRC), next(NODE_REG_DST);
  Node memory(NODE_MEMORY), reader(NODE_READER), writer(NODE_WRITER);
  Node external(NODE_EXT), externalIn(NODE_EXT_IN), externalOut(NODE_EXT_OUT), unsupported;
  for (Node* node : {&input, &array, &output, &state, &next, &memory, &reader, &writer,
                    &external, &externalIn, &externalOut, &unsupported})
    named(*node, "n" + std::to_string(node->id));
  input.name = "input\tline\nslash\\";
  array.dimension = array.semanticShape = {2};
  array.semanticShapeFieldDepths = {0};
  array.semanticIndices = {-1};
  array.semanticAxes = {0};
  array.assignTree = {new ExpTree(new ENode(&input), &array)};
  output.assignTree = {new ExpTree(new ENode(&array), &output)};
  // Scheduling edges and AST-only caches must not invent public dependencies.
  input.prev.insert(&unsupported);
  unsupported.next.insert(&input);
  input.valTree = new ExpTree(new ENode(&unsupported), &input);
  state.bindReg(&next);
  state.assignTree = {new ExpTree(new ENode(&next), &state)};
  state.clock = &input;
  next.assignTree = {new ExpTree(new ENode(&input), &next)};
  ENode* reset = new ENode(OP_RESET);
  reset->child = {new ENode(&input), new ENode(&state)};
  state.resetTree = new ExpTree(reset, &state);
  state.reset = UINTRESET;
  memory.set_memory(8, 0, 1);
  memory.add_member(&reader);
  memory.add_member(&writer);
  ENode* readMemory = new ENode(OP_READ_MEM);
  readMemory->memoryNode = &memory;
  readMemory->child = {new ENode(&input)};
  reader.assignTree = {new ExpTree(readMemory, &reader)};
  ENode* writeMemory = new ENode(OP_WRITE_MEM);
  writeMemory->memoryNode = &memory;
  writeMemory->child = {new ENode(&input), new ENode(&output)};
  writer.assignTree = {new ExpTree(writeMemory, &writer)};
  external.externalPorts = {&externalIn, &externalOut};
  external.add_member(&externalIn);
  external.add_member(&externalOut);
  ENode* call = new ENode(OP_EXT_FUNC);
  call->child = {new ENode(&externalIn)};
  external.assignTree = {new ExpTree(call, &external)};
  ENode* result = new ENode(OP_EXT_FUNC);
  result->child = {new ENode(&external)};
  externalOut.assignTree = {new ExpTree(result, &externalOut)};
  unsupported.assignTree = {new ExpTree(new ENode(static_cast<OPType>(63)), &unsupported)};
  circuit.allNodes = {&input, &array, &output, &state, &next, &reader, &writer,
                      &external, &externalIn, &externalOut, &unsupported};
  circuit.memory = {&memory};
  circuit.external = {&external};
  const auto initial = SemanticNodeSnapshot::capture(circuit);
  Assert(initial.nodes.size() == 12, "live inventory must include storage and external Nodes");
  Assert(has(initial, input, array, "dependency") && has(initial, array, output, "dependency"), "missing named data boundary");
  Assert(!has(initial, unsupported, input, "dependency"), "scheduling/cache edge leaked into exchange");
  Assert(has(initial, next, state, "state_update") && !has(initial, next, state, "dependency"), "state update became a combinational edge");
  Assert(has(initial, state, state, "dependency"), "actual self read was dropped");
  Assert(has(initial, memory, reader, "storage_read") && has(initial, writer, memory, "storage_write"), "missing actual storage edge");
  Assert(!has(initial, reader, writer, "dependency"), "reader/writer scheduling constraint became a data edge");
  Assert(has(initial, externalIn, external, "external_binding") &&
         has(initial, external, externalOut, "external_binding"), "missing directed external binding");
  Assert(!has(initial, externalIn, externalOut, "external_binding"), "blackbox port cross product leaked into exchange");
  Assert(!initial.coverage.at("unknown").complete && initial.coverage.at("unknown").unresolved == 1,
         "unsupported expression claimed complete connection coverage");

  SemanticNodeExchange snapshot(circuit, (directory / "snapshot").string(), "snapshot");
  snapshot.finishSnapshot("Init");
  const auto runId = circuit.semanticNodeRunId;
  Assert(!std::filesystem::exists(directory / "snapshot/evolution.tsv"), "snapshot must not invent evolution");
  Assert(read(directory / "snapshot/nodes.tsv").find("input\\tline\\nslash\\\\") != std::string::npos,
         "TSV did not escape native Node name");
  const auto edgeRow = [](const Node& source, const Node& target) {
    return std::to_string(source.id) + '\t' + std::to_string(target.id) + '\n';
  };
  const auto edgeBody = [&](const char* name) {
    const auto table = read(directory / "snapshot" / name);
    return table.substr(table.find('\n') + 1);
  };
  const std::string edgeHeader = "src_id\tdst_id\n";
  Assert(edgeBody("edges.tsv") == edgeHeader + edgeRow(input, array) + edgeRow(input, state) +
         edgeRow(input, next) + edgeRow(input, reader) + edgeRow(input, writer) + edgeRow(array, output) +
         edgeRow(output, writer) + edgeRow(state, state) + "#footer\t{\"complete\":true,\"rowCount\":8}\n",
         "directed edge table differs from the resolved dependencies");
  Assert(edgeBody("native-adjacency.tsv") == edgeHeader + edgeRow(unsupported, input) +
         "#footer\t{\"complete\":true,\"rowCount\":1}\n", "native adjacency does not reflect Node::next");
  const std::string resetHeader = "src_id\tcurrent_id\tnext_id\n";
  const auto resetRow = [&](const Node& source) {
    return std::to_string(source.id) + '\t' + std::to_string(state.id) + '\t' + std::to_string(next.id) + '\n';
  };
  Assert(edgeBody("synchronous-reset-reads.tsv") == resetHeader + resetRow(input) + resetRow(state) +
         "#footer\t{\"complete\":true,\"rowCount\":2}\n", "synchronous reset tree reads were not exported");
  state.reset = ASYRESET;
  SemanticNodeExchange asyncSnapshot(circuit, (directory / "async").string(), "snapshot");
  asyncSnapshot.finishSnapshot("Init");
  const auto asyncTable = read(directory / "async/synchronous-reset-reads.tsv");
  Assert(asyncTable.substr(asyncTable.find('\n') + 1) ==
         resetHeader + "#footer\t{\"complete\":true,\"rowCount\":0}\n", "async reset was exported as synchronous");

  SemanticNodeExchange trace(circuit, (directory / "trace").string(), "trace");
  Assert(circuit.semanticNodeRunId == runId && !runId.empty(), "same native graph changed run identity across exports");
  std::vector<Node*> members{array.arrayMemberNode(0), array.arrayMemberNode(1)};
  trace.split(&array, members, "synthetic_native_memberization");
  array.status = DEAD_NODE;
  circuit.allNodes.insert(circuit.allNodes.end(), members.begin(), members.end());
  for (Node* member : members) member->assignTree = {new ExpTree(new ENode(&input), member)};
  output.assignTree[0]->setRoot(new ENode(members[0]));
  trace.touch(&output, "synthetic_consumer_rewire");
  trace.touch(&input, "synthetic_implementation_touch");
  trace.commitSplitArray();
  trace.finishSplitArray();
  const auto evolution = read(directory / "trace/evolution.tsv");
  Assert(evolution.find("synthetic_consumer_rewire") != std::string::npos &&
         evolution.find("synthetic_implementation_touch") != std::string::npos, "onsite reasons were lost");
  Assert(evolution.find("lineage\t1") != std::string::npos, "native split lineage missing");
  Assert(read(directory / "trace/before.nodes.tsv").find("\nnode_id\tname_path_json\tnative_name\n") != std::string::npos,
         "static inventory must not be a version history");

  {
    SemanticNodeExchange rejected(circuit, (directory / "rejected").string(), "trace");
    output.name += "_unrecorded";
    bool failed = false;
    try { rejected.commitSplitArray(); }
    catch (const std::logic_error&) { failed = true; }
    Assert(failed, "unrecorded native change was silently backfilled");
    Assert(!std::filesystem::exists(directory / "rejected/evolution.tsv"), "rejected journal published completion");
  }
  {
    graph aliasGraph;
    aliasGraph.name = "OrphanedAliasClock";
    Node representative, alias, constant;
    named(representative, "representative");
    named(alias, "alias");
    named(constant, "constant");
    constant.status = CONSTANT_NODE;
    constant.clock = &alias;
    aliasGraph.allNodes = {&representative, &alias, &constant};
    const SemanticNodeExchangePass aliasPass{"aliasAnalysis", "AliasAnalysis#0", "R0", "R1", false};
    const auto path = directory / "orphaned-alias-clock";
    SemanticNodeExchange orphaned(aliasGraph, path.string(), "trace", "", aliasPass);
    orphaned.merge(&alias, &representative, "identity_alias");
    orphaned.retire(&alias, "identity_alias");
    alias.status = DEAD_NODE;
    orphaned.commitPass();
    orphaned.finishPass();
    const auto mutation = read(path / "native-mutations.jsonl");
    Assert(mutation.find("native_clock_refers_to_retired_node") != std::string::npos &&
           mutation.find("\"clock_node_id\":" + std::to_string(alias.id)) != std::string::npos,
           "retired alias clock of unscheduled constant lost its native evidence");
  }
  graph empty;
  empty.name = "Empty";
  SemanticNodeExchange emptyTrace(empty, (directory / "empty").string(), "trace");
  emptyTrace.commitSplitArray();
  emptyTrace.finishSplitArray();
  Assert(read(directory / "empty/evolution.tsv").find(R"("eventCount":0)") != std::string::npos &&
         std::filesystem::exists(directory / "empty/after.nodes.tsv"), "empty graph inventory or zero-event journal missing");
  return 0;
}
