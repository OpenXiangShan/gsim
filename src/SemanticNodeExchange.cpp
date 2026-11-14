#include "common.h"
#include "SemanticNodeExchange.h"

#include <chrono>
#include <filesystem>
#include <stdexcept>
#include <unordered_set>
#include <unistd.h>

#ifndef GSIM_VERSION
#define GSIM_VERSION "UNKNOWN"
#endif

namespace {

constexpr const char* connectionKinds[] = {
    "dependency", "state_update", "storage_read", "storage_write", "external_binding", "unknown"};

std::vector<Node*> liveNodes(graph& graph) {
  std::map<int, Node*> nodes;
  const auto add = [&](Node* node) {
    if (node && node->status != DEAD_NODE) nodes.emplace(node->id, node);
  };
  for (Node* node : graph.allNodes) add(node);
  for (Node* node : graph.memory) add(node);
  for (Node* node : graph.external) add(node);
  for (const auto& entry : graph.splitArraySources())
    for (Node* node : entry.second) add(node);
  std::vector<Node*> result;
  for (const auto& entry : nodes) result.push_back(entry.second);
  return result;
}

class BoundaryExtractor {
 public:
  explicit BoundaryExtractor(graph& graph) {
    for (const char* kind : connectionKinds) result.coverage.emplace(kind, SemanticConnectionCoverage{});
    nodes = liveNodes(graph);
    for (Node* node : nodes)
      result.nodes.emplace(node->id, SemanticNodeDefinition{node->id, node->identityPath(), node->name});
    for (const auto& replacement : graph.sourceReplacements)
      if (result.nodes.count(replacement.replacementId)) loweredMemories.insert(replacement.originalId);
  }

  SemanticNodeSnapshot capture() {
    for (Node* node : nodes) {
      if (node->type == NODE_INVALID || node->type == NODE_INFER) {
        unresolved(node, "unknown", {}, "unsupported_native_node_kind");
        result.coverage["dependency"].complete = false;
      }
      for (const ExpTree* tree : node->assignTree) expressionTree(node, tree);
      expressionTree(node, node->resetTree);
      if (node->clock) {
        const char* kind = node->type == NODE_EXT ? "external_binding" : "dependency";
        edge(node->clock, node, kind);
      }
      if (node->type == NODE_REG_SRC) {
        if (node->regNext && node->regNext->type == NODE_REG_DST)
          edge(node->regNext, node, "state_update");
        else unresolved(node, "state_update", {}, "missing_native_state_pair");
      }
      if (node->type == NODE_READER || node->type == NODE_WRITER || node->type == NODE_READWRITER) {
        if (node->parent && node->parent->type == NODE_MEMORY) {
          if (node->parent->status == DEAD_NODE) {
            // Scalar depth-one lowering moved the writer expressions into
            // the register. The old port keeps only a historical parent.
            if (node->type != NODE_WRITER || !node->assignTree.empty() ||
                !loweredMemories.count(node->parent->id))
              throw std::runtime_error("Active memory port refers to a retired storage: " + node->name);
          } else {
            if (node->type != NODE_WRITER) edge(node->parent, node, "storage_read");
            if (node->type != NODE_READER) edge(node, node->parent, "storage_write");
          }
        }
        // CHIRRTL mports carry the storage on the actual memory expression;
        // parent is absent there and is intentionally not inferred by name.
      }
      if (node->type == NODE_EXT) externalBindings(node);
    }
    for (const auto& connection : result.connections) {
      auto& coverage = result.coverage.at(connection.kind);
      if (connection.resolution == "resolved") ++coverage.resolved;
      else ++coverage.unresolved;
    }
    return std::move(result);
  }

 private:
  SemanticNodeSnapshot result;
  std::vector<Node*> nodes;
  std::unordered_set<int> loweredMemories;

  void unresolved(Node* target, const std::string& kind, std::vector<int> candidates,
                  const std::string& reason) {
    result.coverage[kind].complete = false;
    candidates.erase(std::remove_if(candidates.begin(), candidates.end(), [&](int candidate) {
      return !result.nodes.count(candidate);
    }), candidates.end());
    std::sort(candidates.begin(), candidates.end());
    candidates.erase(std::unique(candidates.begin(), candidates.end()), candidates.end());
    result.connections.insert({-1, target->id, kind, "unresolved", std::move(candidates), reason});
  }

  void edge(Node* source, Node* target, const std::string& kind) {
    if (!result.nodes.count(target->id))
      throw std::runtime_error("Semantic connection target is outside the live Node inventory: " +
                               target->name + "; kind=" + kind);
    if (!source || !result.nodes.count(source->id)) {
      unresolved(target, kind, {}, "native_reference_outside_live_inventory");
      return;
    }
    result.connections.insert({source->id, target->id, kind, "resolved", {}, {}});
  }

  static bool nativeExternalPort(Node* external, Node* port) {
    return std::find(external->externalPorts.begin(), external->externalPorts.end(), port) !=
           external->externalPorts.end();
  }

  void externalBindings(Node* external) {
    for (Node* port : external->externalPorts) {
      if (!port) {
        unresolved(external, "external_binding", {}, "missing_native_external_port");
      } else if (port->type == NODE_EXT_IN || port == external->clock) {
        edge(port, external, "external_binding");
      } else if (port->type == NODE_EXT_OUT) {
        edge(external, port, "external_binding");
      } else {
        unresolved(external, "external_binding", {port->id}, "unsupported_native_external_port_direction");
      }
    }
  }

  void expressionTree(Node* target, const ExpTree* tree) {
    if (!tree) return;
    expressions(target, tree->getRoot());
    // The lvalue root names the destination. Its children are actual reads
    // (in particular dynamic indices), so only those participate here.
    if (tree->getlval())
      for (const ENode* child : tree->getlval()->child) expressions(target, child);
  }

  void expressions(Node* target, const ENode* root) {
    std::vector<const ENode*> pending{root};
    std::unordered_set<const ENode*> visited;
    while (!pending.empty()) {
      const ENode* expression = pending.back();
      pending.pop_back();
      if (!expression || !visited.insert(expression).second) continue;
      if (expression->opType < OP_EMPTY || expression->opType > OP_STMT_NODE) {
        unresolved(target, "unknown", {}, "unsupported_active_expression_operation");
        result.coverage["dependency"].complete = false;
      }
      if (expression->nodePtr) {
        Node* source = expression->nodePtr;
        const char* kind = "dependency";
        if (target->type == NODE_REG_SRC && source == target->regNext) kind = "state_update";
        else if ((target->type == NODE_EXT && nativeExternalPort(target, source)) ||
                 (source->type == NODE_EXT && nativeExternalPort(source, target)))
          kind = "external_binding";
        edge(source, target, kind);
      }
      if (expression->memoryNode) {
        if (expression->opType == OP_READ_MEM) edge(expression->memoryNode, target, "storage_read");
        else if (expression->opType == OP_WRITE_MEM) edge(target, expression->memoryNode, "storage_write");
        else {
          unresolved(target, "unknown", {expression->memoryNode->id}, "unsupported_active_memory_operation");
          result.coverage["storage_read"].complete = false;
          result.coverage["storage_write"].complete = false;
        }
      }
      pending.insert(pending.end(), expression->child.begin(), expression->child.end());
    }
  }
};

} // namespace

SemanticNodeSnapshot SemanticNodeSnapshot::capture(graph& graph) {
  return BoundaryExtractor(graph).capture();
}

namespace {

std::string jsonString(const std::string& value) {
  std::string result = "\"";
  constexpr char hex[] = "0123456789abcdef";
  for (const unsigned char ch : value) {
    if (ch == '"') result += "\\\"";
    else if (ch == '\\') result += "\\\\";
    else if (ch == '\n') result += "\\n";
    else if (ch == '\r') result += "\\r";
    else if (ch == '\t') result += "\\t";
    else if (ch < 32) {
      result += "\\u00";
      result += hex[ch >> 4];
      result += hex[ch & 15];
    } else result += static_cast<char>(ch);
  }
  return result + '"';
}

std::string tsv(const std::string& value) {
  std::string result;
  for (const char ch : value) {
    if (ch == '\\') result += "\\\\";
    else if (ch == '\t') result += "\\t";
    else if (ch == '\n') result += "\\n";
    else if (ch == '\r') result += "\\r";
    else result += ch;
  }
  return result;
}

template<typename T, typename Encode>
std::string jsonArray(const std::vector<T>& values, Encode encode) {
  std::string result = "[";
  for (size_t i = 0; i < values.size(); ++i) {
    if (i) result += ',';
    result += encode(values[i]);
  }
  return result + ']';
}

std::string integers(const std::vector<int>& values) {
  return jsonArray(values, [](int value) { return std::to_string(value); });
}

std::string pathJson(const SemanticNodeDefinition& node) {
  return node.path.empty() ? "null" : jsonArray(node.path, jsonString);
}

std::string nodeJson(const SemanticNodeDefinition& node) {
  return "{\"node_id\":" + std::to_string(node.id) + ",\"name_path_json\":" + pathJson(node) +
         ",\"native_name\":" + jsonString(node.name) + '}';
}

std::string connectionJson(int id, const SemanticConnectionDefinition& edge) {
  return "{\"connection_id\":" + std::to_string(id) + ",\"source_node_id\":" +
      (edge.source < 0 ? "null" : std::to_string(edge.source)) + ",\"target_node_id\":" +
      std::to_string(edge.target) + ",\"kind\":" + jsonString(edge.kind) +
      ",\"resolution\":" + jsonString(edge.resolution) + ",\"candidate_sources_json\":" +
      integers(edge.candidates) + ",\"reason\":" +
      (edge.reason.empty() ? "null" : jsonString(edge.reason)) + '}';
}

std::string coverageJson(const SemanticNodeSnapshot& snapshot) {
  std::string result = "{";
  for (const char* kind : connectionKinds) {
    if (result.size() != 1) result += ',';
    const auto& coverage = snapshot.coverage.at(kind);
    result += jsonString(kind) + ":{\"status\":" + jsonString(coverage.complete ? "complete" : "partial") +
        ",\"resolved\":" + std::to_string(coverage.resolved) +
        ",\"unresolved\":" + std::to_string(coverage.unresolved) + '}';
  }
  return result + '}';
}

void checkFile(const std::ofstream& output) {
  if (!output) throw std::runtime_error("Cannot write SemanticNode exchange");
}

} // namespace

struct SemanticNodeExchange::Impl {
  struct Lineage {
    int parent, child;
    std::vector<int> coordinates;
  };
  struct Journal {
    std::map<int, SemanticNodeDefinition> beforeNodes, afterNodes;
    std::map<int, SemanticConnectionDefinition> beforeConnections, afterConnections;
    std::vector<Lineage> lineage;
    std::set<std::string> reasons;
    size_t afterNodeCount = 0, afterConnectionCount = 0;
    SemanticNodeSnapshot coverageSummary;
  };

  class graph& graph;
  std::filesystem::path directory;
  std::string mode, runId, sessionId, inputSha256;
  SemanticNodeSnapshot before;
  std::map<SemanticConnectionDefinition, int> connectionIds;
  int nextConnectionId = 1;
  std::set<int> dirty;
  std::vector<Lineage> lineage;
  std::set<std::string> reasons;
  std::unique_ptr<Journal> journal;
  bool recorded = false;
  bool finished = false;

  Impl(class graph& source, const std::string& path, const std::string& exportMode,
       const std::string& inputHash) : graph(source), directory(path), mode(exportMode), inputSha256(inputHash) {
    if (mode != "snapshot" && mode != "trace") throw std::invalid_argument("Invalid SemanticNode exchange mode");
    if (path.empty()) throw std::invalid_argument("SemanticNode exchange directory is empty");
    if (graph.name.empty()) throw std::invalid_argument("SemanticNode exchange graph identity is empty");
    if (!inputHash.empty() && (inputHash.size() != 64 ||
        inputHash.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos))
      throw std::invalid_argument("SemanticNode exchange input SHA256 must contain 64 hexadecimal characters");
    std::filesystem::create_directories(directory);
    static unsigned long long sessionCounter = 0;
    const auto now = std::chrono::system_clock::now().time_since_epoch().count();
    if (graph.semanticNodeRunId.empty())
      graph.semanticNodeRunId = "gsim-" + std::to_string(getpid()) + '-' + std::to_string(now);
    runId = graph.semanticNodeRunId;
    sessionId = runId + '-' + std::to_string(++sessionCounter);
    if (mode == "trace") {
      before = SemanticNodeSnapshot::capture(graph);
      assignConnectionIds(before);
      writeSnapshot(before, "before.", "Init", sessionId + "-before");
    }
  }

  void assignConnectionIds(const SemanticNodeSnapshot& snapshot) {
    for (const auto& edge : snapshot.connections)
      if (!connectionIds.count(edge)) connectionIds.emplace(edge, nextConnectionId++);
  }

  std::string namespaceJson() const {
    return "\"schema\":\"semantic-node-exchange.v1\",\"engine\":\"gsim\",\"run_id\":" +
        jsonString(runId) + ",\"graph_id\":" + jsonString(graph.name) +
        ",\"exchange_session_id\":" + jsonString(sessionId);
  }

  void writeSnapshot(const SemanticNodeSnapshot& snapshot, const std::string& prefix,
                     const std::string& stage, const std::string& snapshotId) {
    std::string metadata = namespaceJson() + ",\"snapshot_id\":" + jsonString(snapshotId) +
        ",\"root_name\":" + jsonString(graph.name) + ",\"stage\":" + jsonString(stage) +
        ",\"producer_version\":" + jsonString(GSIM_VERSION);
    if (!inputSha256.empty()) metadata += ",\"input_identity\":{\"sha256\":" + jsonString(inputSha256) + '}';
    std::ofstream nodes(directory / (prefix + "nodes.tsv"));
    if (!nodes) throw std::runtime_error("Cannot open SemanticNode snapshot Nodes");
    nodes << "#meta\t{" << metadata << ",\"table\":\"nodes\"}\n"
          << "node_id\tname_path_json\tnative_name\n";
    for (const auto& entry : snapshot.nodes) {
      const auto& node = entry.second;
      nodes << node.id << '\t' << (node.path.empty() ? "\\N" : tsv(pathJson(node)))
            << '\t' << tsv(node.name) << '\n';
    }
    nodes << "#footer\t{\"complete\":true,\"rowCount\":" << snapshot.nodes.size()
          << ",\"nodeInventoryComplete\":true}\n";
    nodes.close();
    checkFile(nodes);

    std::map<int, const SemanticConnectionDefinition*> ordered;
    for (const auto& edge : snapshot.connections) ordered.emplace(connectionIds.at(edge), &edge);
    std::ofstream connections(directory / (prefix + "connections.tsv"));
    if (!connections) throw std::runtime_error("Cannot open SemanticNode snapshot connections");
    connections << "#meta\t{" << metadata << ",\"table\":\"connections\"}\n"
                << "connection_id\tsource_node_id\ttarget_node_id\tkind\tresolution\tcandidate_sources_json\treason\n";
    for (const auto& entry : ordered) {
      const auto& edge = *entry.second;
      connections << entry.first << '\t' << (edge.source < 0 ? "\\N" : std::to_string(edge.source))
                  << '\t' << edge.target << '\t' << edge.kind << '\t' << edge.resolution
                  << '\t' << tsv(integers(edge.candidates)) << '\t'
                  << (edge.reason.empty() ? "\\N" : tsv(edge.reason)) << '\n';
    }
    connections << "#footer\t{\"complete\":true,\"rowCount\":" << snapshot.connections.size()
                << ",\"connectionCoverage\":" << coverageJson(snapshot) << "}\n";
    connections.close();
    checkFile(connections);
  }

  void touch(Node* node, const char* reason) {
    if (finished || recorded) throw std::logic_error("SemanticNode exchange transaction is already committed");
    if (mode != "trace") return;
    if (!node || !reason || !*reason) throw std::invalid_argument("Invalid native SemanticNode touch");
    dirty.insert(node->id);
    reasons.insert(reason);
  }

  void split(Node* parent, const std::vector<Node*>& members, const char* reason) {
    touch(parent, reason);
    if (mode != "trace") return;
    for (size_t index = 0; index < members.size(); ++index) {
      dirty.insert(members[index]->id);
      std::vector<int> coordinates(parent->dimension.size());
      size_t remaining = index;
      for (size_t axis = coordinates.size(); axis-- > 0;) {
        coordinates[axis] = remaining % static_cast<size_t>(parent->dimension[axis]);
        remaining /= static_cast<size_t>(parent->dimension[axis]);
      }
      lineage.push_back({parent->id, members[index]->id, std::move(coordinates)});
    }
  }

  Journal commit(const SemanticNodeSnapshot& actual) {
    Journal journal;
    journal.afterNodeCount = actual.nodes.size();
    journal.afterConnectionCount = actual.connections.size();
    journal.coverageSummary.coverage = actual.coverage;
    journal.reasons = reasons;
    for (const auto& entry : before.nodes) {
      const auto after = actual.nodes.find(entry.first);
      if (after == actual.nodes.end() || !(after->second == entry.second)) {
        if (!dirty.count(entry.first)) throw std::logic_error("Public Node changed without native rewrite evidence");
      }
      if (dirty.count(entry.first)) journal.beforeNodes.emplace(entry);
    }
    for (const auto& entry : actual.nodes) {
      if (!before.nodes.count(entry.first) && !dirty.count(entry.first))
        throw std::logic_error("Public Node added without native rewrite evidence");
      if (dirty.count(entry.first)) journal.afterNodes.emplace(entry);
    }
    const auto evidence = [&](const SemanticConnectionDefinition& edge) {
      if (dirty.count(edge.target) || (edge.source >= 0 && dirty.count(edge.source))) return true;
      for (const int candidate : edge.candidates) if (dirty.count(candidate)) return true;
      return false;
    };
    for (const auto& edge : before.connections) {
      if (actual.connections.count(edge)) continue;
      if (!evidence(edge)) throw std::logic_error("Public connection removed without native rewrite evidence");
      journal.beforeConnections.emplace(connectionIds.at(edge), edge);
    }
    assignConnectionIds(actual);
    for (const auto& edge : actual.connections) {
      if (before.connections.count(edge)) continue;
      if (!evidence(edge)) throw std::logic_error("Public connection added without native rewrite evidence");
      journal.afterConnections.emplace(connectionIds.at(edge), edge);
    }
    for (const auto& relation : lineage) {
      if (!journal.beforeNodes.count(relation.parent) || !journal.afterNodes.count(relation.child))
        throw std::logic_error("Native split lineage has no live transaction boundary endpoint");
      journal.lineage.push_back(relation);
    }
    return journal;
  }

  void verify(const Journal& journal, const SemanticNodeSnapshot& actual) {
    auto nodes = before.nodes;
    auto connections = before.connections;
    for (const auto& entry : journal.beforeNodes) nodes.erase(entry.first);
    for (const auto& entry : journal.afterNodes) nodes.emplace(entry);
    for (const auto& entry : journal.beforeConnections) connections.erase(entry.second);
    for (const auto& entry : journal.afterConnections) connections.insert(entry.second);
    if (nodes != actual.nodes || connections != actual.connections)
      throw std::logic_error("Native SemanticNode journal does not reconstruct the independent actual snapshot");
    for (const auto& edge : connections) {
      if (!nodes.count(edge.target) || (edge.source >= 0 && !nodes.count(edge.source)))
        throw std::logic_error("Reconstructed public connection has a dead endpoint");
      for (const int candidate : edge.candidates)
        if (!nodes.count(candidate)) throw std::logic_error("Reconstructed unresolved candidate is dead");
    }
  }

  void writeJournal(const Journal& journal) {
    std::ofstream output(directory / "evolution.tsv");
    if (!output) throw std::runtime_error("Cannot open SemanticNode evolution journal");
    output << "record\tseq\tordinal\taction\treason\tsubject\tside\tobject_id\tdetail_json\n";
    unsigned seq = 0, ordinal = 0;
    const auto row = [&](const char* record, const std::string& action, const std::string& reason,
                         const char* subject, const char* side, int id, const std::string& detail) {
      output << record << '\t' << seq << '\t' << ordinal++ << '\t'
             << (action.empty() ? "\\N" : tsv(action)) << '\t'
             << (reason.empty() ? "\\N" : tsv(reason)) << '\t'
             << (subject ? subject : "\\N") << '\t' << (side ? side : "\\N") << '\t'
             << (id < 0 ? "\\N" : std::to_string(id)) << '\t' << tsv(detail) << '\n';
    };
    std::string header = '{' + namespaceJson() + ",\"pass\":\"splitArray\",\"mode\":\"trace\","
        "\"root_name\":" + jsonString(graph.name) + ",\"before_snapshot_id\":" +
        jsonString(sessionId + "-before") + ",\"after_snapshot_id\":" + jsonString(sessionId + "-after") +
        ",\"producer_version\":" + jsonString(GSIM_VERSION) +
        ",\"connection_scope\":\"active-named-boundaries\"";
    if (!inputSha256.empty()) header += ",\"input_identity\":{\"sha256\":" + jsonString(inputSha256) + '}';
    row("header", {}, {}, nullptr, nullptr, -1, header + '}');
    const size_t beforeCount = journal.beforeNodes.size() + journal.beforeConnections.size();
    const size_t afterCount = journal.afterNodes.size() + journal.afterConnections.size();
    if (beforeCount || afterCount) {
      seq = 1;
      ordinal = 0;
      const std::string action = !beforeCount ? "add" : !afterCount ? "delete" : "replace";
      const std::vector<std::string> eventReasons(journal.reasons.begin(), journal.reasons.end());
      row("event", action, "split_array_native_rewrites", nullptr, nullptr, -1,
          "{\"pass\":\"splitArray\",\"reasons\":" + jsonArray(eventReasons, jsonString) + '}');
      for (const auto& entry : journal.beforeNodes)
        row("edit", {}, {}, "node", "before", entry.first, nodeJson(entry.second));
      for (const auto& entry : journal.beforeConnections)
        row("edit", {}, {}, "connection", "before", entry.first, connectionJson(entry.first, entry.second));
      for (const auto& entry : journal.afterNodes)
        row("edit", {}, {}, "node", "after", entry.first, nodeJson(entry.second));
      for (const auto& entry : journal.afterConnections)
        row("edit", {}, {}, "connection", "after", entry.first, connectionJson(entry.first, entry.second));
      for (const auto& relation : journal.lineage)
        row("lineage", {}, {}, "node", "before", relation.parent,
            "{\"to_node_id\":" + std::to_string(relation.child) +
            ",\"relation\":\"split\",\"coordinates\":" + integers(relation.coordinates) + '}');
    }
    row("footer", {}, {}, nullptr, nullptr, -1,
        "{\"complete\":true,\"replayComplete\":true,\"eventCount\":" + std::to_string(seq) +
        ",\"beforeNodeCount\":" + std::to_string(before.nodes.size()) +
        ",\"beforeConnectionCount\":" + std::to_string(before.connections.size()) +
        ",\"afterNodeCount\":" + std::to_string(journal.afterNodeCount) +
        ",\"afterConnectionCount\":" + std::to_string(journal.afterConnectionCount) +
        ",\"nodeInventoryComplete\":true,\"connectionCoverage\":" + coverageJson(journal.coverageSummary) + '}');
    output.close();
    checkFile(output);
  }

  void commitSplitArray() {
    if (finished || recorded) throw std::logic_error("Invalid SemanticNode native transaction lifecycle");
    if (mode == "trace") {
      // This journal is fixed inside the producer pass. Export cannot complete
      // missing edits from a later independently captured after snapshot.
      const auto committed = SemanticNodeSnapshot::capture(graph);
      journal = std::make_unique<Journal>(commit(committed));
      verify(*journal, committed);
    }
    recorded = true;
  }

  void finishSplitArray() {
    if (finished || !recorded) throw std::logic_error("Native SemanticNode transaction was not committed");
    if (mode == "snapshot") {
      finishSnapshot("SplitArray");
      return;
    }
    const auto actualAfter = SemanticNodeSnapshot::capture(graph);
    verify(*journal, actualAfter);
    writeSnapshot(actualAfter, "after.", "SplitArray", sessionId + "-after");
    writeJournal(*journal);
    finished = true;
  }

  void finishSnapshot(const std::string& stage) {
    if (finished || mode != "snapshot") throw std::logic_error("Invalid SemanticNode snapshot lifecycle");
    const auto actual = SemanticNodeSnapshot::capture(graph);
    assignConnectionIds(actual);
    writeSnapshot(actual, "", stage, sessionId + "-snapshot");
    finished = true;
  }
};

SemanticNodeExchange::SemanticNodeExchange(graph& graph, const std::string& directory,
    const std::string& mode, const std::string& inputSha256) :
    impl(std::make_unique<Impl>(graph, directory, mode, inputSha256)) {}
SemanticNodeExchange::~SemanticNodeExchange() = default;
void SemanticNodeExchange::touch(Node* node, const char* reason) { impl->touch(node, reason); }
void SemanticNodeExchange::split(Node* parent, const std::vector<Node*>& members, const char* reason) {
  impl->split(parent, members, reason);
}
void SemanticNodeExchange::commitSplitArray() { impl->commitSplitArray(); }
void SemanticNodeExchange::finishSplitArray() { impl->finishSplitArray(); }
void SemanticNodeExchange::finishSnapshot(const std::string& stage) { impl->finishSnapshot(stage); }
