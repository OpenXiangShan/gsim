#include "common.h"
#include "structureStats.h"

#include <filesystem>
#include <string_view>

namespace {

std::ofstream openStatsFile(const std::filesystem::path& path, std::ios_base::openmode mode = std::ios::out) {
  std::ofstream stream;
  stream.exceptions(std::ios::failbit | std::ios::badbit);
  stream.open(path, mode);
  return stream;
}

std::string instancePath(const std::vector<std::string>& path, size_t depth) {
  std::string result;
  for (size_t index = 0; index < depth; ++index) {
    if (index) result += '.';
    result += path[index];
  }
  return result;
}

void tsvField(std::ostream& output, std::string_view value) {
  if (value.find_first_of("\t\n\r\"") == std::string_view::npos) {
    output << value;
    return;
  }
  output << '"';
  for (char c : value) {
    if (c == '"') output << '"';
    output << c;
  }
  output << '"';
}

bool isStateValue(const Node& node) {
  return node.type == NODE_REG_SRC || node.type == NODE_READER || node.type == NODE_READWRITER;
}

bool resetIsEmitted(const SuperNode* super) {
  return super->resetNode->status != CONSTANT_NODE;
}

void collectReads(const ExpTree& tree, const SuperNode& reader, const std::vector<bool>& members,
                  std::vector<const ENode*>& pending, std::vector<const Node*>& producers) {
  pending.push_back(tree.getRoot());
  // Dynamic indices on an assignment destination are reads; its root is a write.
  if (const ENode* target = tree.getlval()) {
    pending.insert(pending.end(), target->child.begin(), target->child.end());
  }
  while (!pending.empty()) {
    const ENode* expression = pending.back();
    pending.pop_back();
    if (!expression) continue;
    const Node* producer = expression->nodePtr;
    if (producer && producer->super != &reader && producer->id >= 0 &&
        static_cast<size_t>(producer->id) < members.size() && members[producer->id]) {
      producers.push_back(producer);
    }
    pending.insert(pending.end(), expression->child.begin(), expression->child.end());
  }
}

}  // namespace

void recordStructurePhase(const graph& circuit, const char* phase, bool first) {
  if (globalConfig.StructureStatsDirectory.empty()) return;
  const auto directory = std::filesystem::path(globalConfig.StructureStatsDirectory);
  if (first) std::filesystem::create_directories(directory);
  auto file = openStatsFile(directory / "phases.tsv", first ? std::ios::out : std::ios::app);
  if (first) file << "phase\tsupernodes\treset_groups\n";
  file << phase << '\t' << circuit.sortedSuper.size() << '\t' << circuit.allReset.size() << '\n';
  file.close();
}

void writeStructureSnapshot(const graph& circuit, bool atEmission) {
  if (globalConfig.StructureStatsDirectory.empty()) return;
  const auto root = std::filesystem::path(globalConfig.StructureStatsDirectory);
  const auto directory = atEmission ? root : root / "partition";
  std::filesystem::create_directories(directory);
  auto groups = openStatsFile(directory / "groups.tsv");
  auto nodes = openStatsFile(directory / "nodes.tsv");
  auto edges = openStatsFile(directory / "edges.tsv");
  groups << "supernode_id\tis_reset_group\tis_emitted\n";
  nodes << "id\tsupernode_id\ttype\twidth\tname\tmodule_def\tis_reset_group\tinstance_path\tis_emitted\n";
  edges << "producer_node_id\treader_supernode_id\tis_state_read\n";

  std::map<std::string, std::string_view> modules;
  for (const auto& scope : circuit.sourceScopes) {
    modules.emplace(instancePath(scope.semanticPath, scope.semanticPath.size()), scope.module);
  }
  std::vector<bool> members;
  size_t emitted = 0;
  size_t emittedReset = 0;
  auto writeMembers = [&](const std::vector<SuperNode*>& supers, bool reset) {
    for (const SuperNode* super : supers) {
      const bool emits = atEmission && (reset ? resetIsEmitted(super) : super->cppId >= 0);
      (reset ? emittedReset : emitted) += emits;
      groups << super->id << '\t' << reset << '\t' << emits << '\n';
      for (const Node* node : super->member) {
        Assert(node->id >= 0 && node->super == super, "Invalid final structure membership for %s", node->name.c_str());
        if (static_cast<size_t>(node->id) >= members.size()) members.resize(node->id + 1);
        Assert(!members[node->id], "Repeated final structure membership for %s", node->name.c_str());
        members[node->id] = true;
        Assert(node->semanticScopeDepth >= 0 && static_cast<size_t>(node->semanticScopeDepth) <= node->semanticPath.size(),
               "Invalid source scope for %s", node->name.c_str());
        const std::string scope = instancePath(node->semanticPath, node->semanticScopeDepth);
        const auto module = modules.find(scope);
        nodes << node->id << '\t' << super->id << '\t' << nativeNodeTypeName(node->type) << '\t' << node->width << '\t';
        tsvField(nodes, node->name);
        nodes << '\t';
        if (module != modules.end()) tsvField(nodes, module->second);
        nodes << '\t' << reset << '\t';
        tsvField(nodes, scope);
        nodes << '\t' << emits << '\n';
      }
    }
  };
  writeMembers(circuit.sortedSuper, false);
  writeMembers(circuit.allReset, true);

  std::vector<const ENode*> pending;
  std::vector<const Node*> producers;
  auto writeReads = [&](const std::vector<SuperNode*>& supers, bool reset) {
    for (const SuperNode* super : supers) {
      if (atEmission && reset && !resetIsEmitted(super)) continue;
      producers.clear();
      for (const Node* node : super->member) {
        // The implicit $NEXT-to-current register copy updates state at the cycle boundary.
        if (node->type == NODE_REG_SRC) continue;
        for (const ExpTree* tree : node->assignTree) {
          collectReads(*tree, *super, members, pending, producers);
        }
      }
      std::sort(producers.begin(), producers.end(), [](const Node* left, const Node* right) {
        return left->id < right->id;
      });
      producers.erase(std::unique(producers.begin(), producers.end()), producers.end());
      for (const Node* producer : producers) {
        edges << producer->id << '\t' << super->id << '\t' << isStateValue(*producer) << '\n';
      }
    }
  };
  writeReads(circuit.sortedSuper, false);
  writeReads(circuit.allReset, true);

  groups.close();
  nodes.close();
  edges.close();
  if (!atEmission) {
    std::filesystem::copy_file(root / "phases.tsv", directory / "phases.tsv",
                               std::filesystem::copy_options::overwrite_existing);
    return;
  }
  recordStructurePhase(circuit, "cppEmitter.graph");
  auto phases = openStatsFile(directory / "phases.tsv", std::ios::app);
  phases << "cppEmitter.emitted\t" << emitted << '\t' << emittedReset << '\n';
  phases.close();
}
