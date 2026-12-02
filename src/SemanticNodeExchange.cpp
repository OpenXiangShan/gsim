#include "common.h"
#include "SemanticNodeExchange.h"
#include "util.h"

#include <charconv>
#include <chrono>
#include <filesystem>
#include <functional>
#include <optional>
#include <sstream>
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
    if (node && node->status != DEAD_NODE && node->status != SPLITTED_NODE) nodes.emplace(node->id, node);
  };
  for (Node* node : graph.allNodes) add(node);
  for (Node* node : graph.memory) add(node);
  for (Node* node : graph.external) add(node);
  for (const auto& entry : graph.splitArraySources())
    for (Node* node : entry.second) add(node);
  for (const auto& slice : graph.bitSliceSources) add(slice.member);
  std::vector<Node*> result;
  for (const auto& entry : nodes) result.push_back(entry.second);
  return result;
}

std::string rhsName(const Node* node) {
  std::string name;
  if (node) for (const auto& part : node->identityPath()) {
    if (!name.empty()) name += '.';
    name += part;
  }
  return name;
}

const ENode* rhsRoot(const Node* node) {
  return node->assignTree.empty() || !node->assignTree.front() ? nullptr : node->assignTree.front()->getRoot();
}

bool rhsSignView(const ENode* root) {
  return root && (root->opType == OP_ASUINT || root->opType == OP_ASSINT);
}

const ENode* rhsReference(const ENode* root) {
  if (root && root->nodePtr) return root;
  if (rhsSignView(root) && root->child.size() == 1 && root->child.front() && root->child.front()->nodePtr)
    return root->child.front();
  return nullptr;
}

std::string rhsClass(const ENode* root) {
  if (!root) return "\\N";
  switch (root->opType) {
    case OP_EMPTY:
      if (root->nodePtr) return root->child.empty() ? "reference" : "array_index";
      break;
    case OP_INDEX_INT: case OP_INDEX: return "array_index";
    case OP_ASUINT: case OP_ASSINT: return "sign_view";
    case OP_BITS: return "kSliceStatic";
    case OP_INT: return "kConstant";
    case OP_MUX: return "kMux";
    case OP_ADD: return "kAdd";
    case OP_SUB: return "kSub";
    case OP_MUL: return "kMul";
    case OP_DIV: return "kDiv";
    case OP_REM: return "kMod";
    case OP_LT: return "kLt";
    case OP_LEQ: return "kLe";
    case OP_GT: return "kGt";
    case OP_GEQ: return "kGe";
    case OP_EQ: return "kEq";
    case OP_NEQ: return "kNe";
    case OP_AND: return "kAnd";
    case OP_OR: return "kOr";
    case OP_XOR: return "kXor";
    case OP_NOT: return "kNot";
    case OP_CAT: return "kConcat";
    case OP_ANDR: return "kReduceAnd";
    case OP_ORR: return "kReduceOr";
    case OP_XORR: return "kReduceXor";
    default: break;
  }
  return std::string("other:") + nativeExpressionOpName(root->opType);
}

std::optional<int64_t> rhsConstantIndex(const ENode* index) {
  if (!index) return {};
  if (index->opType == OP_INDEX_INT && index->values.size() == 1) return index->values.front();
  if (index->opType != OP_INDEX || index->child.size() != 1 || !index->child.front() ||
      index->child.front()->opType != OP_INT) return {};
  const auto [base, text] = firStrBase(index->child.front()->strVal);
  int64_t value;
  const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value, base);
  if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size()) return {};
  return value;
}

void writeRhsIndices(std::ostream& out, const ENode* root) {
  out << '[';
  bool first = true;
  const auto write = [&](const ENode* index) {
    if (!first) out << ',';
    first = false;
    if (const auto value = rhsConstantIndex(index)) out << *value;
    else out << "null";
  };
  if (root && root->nodePtr) {
    for (const auto* child : root->child) write(child);
  } else if (root && (root->opType == OP_INDEX || root->opType == OP_INDEX_INT)) {
    write(root);
  }
  out << ']';
}

class BoundaryExtractor {
 public:
  using OrphanedReference = std::function<void(Node* source, Node* owner, const std::string& kind, bool clock)>;

  explicit BoundaryExtractor(graph& graph, OrphanedReference orphanedReference = {})
      : orphanedReference(std::move(orphanedReference)) {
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
        edge(node->clock, node, kind, true);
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
  OrphanedReference orphanedReference;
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

  void edge(Node* source, Node* target, const std::string& kind, bool clock = false) {
    if (!result.nodes.count(target->id))
      throw std::runtime_error("Semantic connection target is outside the live Node inventory: " +
                               target->name + "; kind=" + kind);
    if (!source || !result.nodes.count(source->id)) {
      unresolved(target, kind, {}, "native_reference_outside_live_inventory");
      if (source && orphanedReference) orphanedReference(source, target, kind, clock);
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

const char* nativeKind(NodeType type) {
  switch (type) {
    case NODE_INVALID: return "NODE_INVALID";
    case NODE_REG_SRC: return "NODE_REG_SRC";
    case NODE_REG_DST: return "NODE_REG_DST";
    case NODE_SPECIAL: return "NODE_SPECIAL";
    case NODE_INP: return "NODE_INP";
    case NODE_OUT: return "NODE_OUT";
    case NODE_MEMORY: return "NODE_MEMORY";
    case NODE_READER: return "NODE_READER";
    case NODE_WRITER: return "NODE_WRITER";
    case NODE_READWRITER: return "NODE_READWRITER";
    case NODE_INFER: return "NODE_INFER";
    case NODE_OTHERS: return "NODE_OTHERS";
    case NODE_REG_RESET: return "NODE_REG_RESET";
    case NODE_EXT_IN: return "NODE_EXT_IN";
    case NODE_EXT_OUT: return "NODE_EXT_OUT";
    case NODE_EXT: return "NODE_EXT";
    default: return "NODE_UNKNOWN";
  }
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

void writeInitSourceScopes(graph& graph, const std::string& directory) {
  std::ofstream scopes(std::filesystem::path(directory) / "init-source-scopes.tsv");
  if (!scopes || !graph.sourceScopeInventoryComplete)
    throw std::runtime_error("Cannot write complete GSIM input scope inventory");
  scopes << "#meta\t{\"schema\":\"gsim.init-scopes.v1\",\"input_sha256\":"
         << jsonString(globalConfig.NodeEvolutionInputSha256) << "}\n"
         << "instance_path_json\tmodule\tmodule_line\tinstance_line\tkind\n";
  for (const auto& scope : graph.sourceScopes) {
    scopes << tsv(jsonArray(scope.semanticPath, jsonString)) << '\t' << tsv(scope.module) << '\t'
           << scope.line << '\t' << scope.instanceLine << '\t' << (scope.external ? "external" : "module") << '\n';
  }
  scopes << "#footer\t{\"complete\":true,\"rowCount\":" << graph.sourceScopes.size() << "}\n";
  scopes.close();
  if (!scopes) throw std::runtime_error("Cannot finish GSIM input scope inventory");
}

namespace {

std::string inventoryExpression(const ENode* root) {
  if (!root) return "null";
  std::ostringstream output;
  output << "{\"op\":\"" << nativeExpressionOpName(root->opType) << "\"";
  if (root->nodePtr) output << ",\"node_id\":" << root->nodePtr->id;
  if (root->memoryNode) output << ",\"memory_id\":" << root->memoryNode->id;
  if (root->width >= 0) output << ",\"width\":" << root->width;
  if (!root->values.empty()) {
    output << ",\"values\":[";
    for (size_t i = 0; i < root->values.size(); ++i) {
      if (i) output << ',';
      output << root->values[i];
    }
    output << ']';
  }
  if (!root->strVal.empty()) output << ",\"text\":" << jsonString(root->strVal);
  output << ",\"children\":[";
  for (size_t i = 0; i < root->child.size(); ++i) {
    if (i) output << ',';
    output << inventoryExpression(root->child[i]);
  }
  return output.str() + "]}";
}

void checkedInventoryStream(std::ofstream& output, const std::filesystem::path& path) {
  output.flush();
  if (!output) throw std::runtime_error("Cannot finish state/action inventory " + path.string());
}

} // namespace

void writeStatePortInventory(graph& graph, const std::string& directory) {
  if (directory.empty()) return;
  std::filesystem::create_directories(directory);
  const auto statePath = std::filesystem::path(directory) / "states.tsv";
  const auto actionPath = std::filesystem::path(directory) / "actions.tsv";
  std::ofstream states(statePath);
  std::ofstream actions(actionPath);
  if (!states || !actions) throw std::runtime_error("Cannot open state/action inventory files in " + directory);
  states << "#meta\t{\"schema\":\"gsim.f36.states.v1\",\"stage\":\"RemoveDeadNodes3\",\"pass_instance\":\"RemoveDeadNodes#2\",\"producer_version\":"
         << jsonString(GSIM_VERSION) << "}\n"
         << "state_id\tname_path_json\tnative_name\tnative_kind\twidth\tsigned\tshape_json\tdepth\tread_latency\twrite_latency\tread_under_write\tclock_node_id\tstate_pair_node_id\tstatus\tsource_origin_role\tsource_kind\tsource_line\tsource_owner_id\n";
  actions << "#meta\t{\"schema\":\"gsim.f36.actions.v1\",\"stage\":\"RemoveDeadNodes3\",\"pass_instance\":\"RemoveDeadNodes#2\",\"producer_version\":"
          << jsonString(GSIM_VERSION) << "}\n"
          << "action_id\towner_state_id\towner_name_path_json\towner_kind\taction_kind\tport_id\tport_kind\tmember_role\tmember_node_id\tmember_width\tmember_signed\tmember_shape_json\tclock_node_id\troot_json\tlvalue_json\tassignment_index\tevidence\n";

  std::map<int, Node*> stateOwners;
  for (Node* node : graph.regsrc) {
    if (!node || node->status == DEAD_NODE || node->status == CONSTANT_NODE || node->status == SPLITTED_NODE) continue;
    stateOwners.emplace(node->id, node);
  }
  for (Node* node : graph.memory) {
    if (!node || node->status == DEAD_NODE || node->status == CONSTANT_NODE || node->status == SPLITTED_NODE) continue;
    stateOwners.emplace(node->id, node);
  }
  for (const auto& [id, node] : stateOwners) {
    const auto path = jsonArray(node->identityPath(), jsonString);
    states << id << '\t' << tsv(path) << '\t' << tsv(node->name) << '\t' << nativeKind(node->type) << '\t'
           << node->width << '\t' << (node->sign ? "true" : "false") << '\t' << tsv(integers(node->dimension)) << '\t'
           << (node->type == NODE_MEMORY ? std::to_string(node->depth) : "\\N") << '\t'
           << (node->type == NODE_MEMORY ? std::to_string(node->rlatency) : "\\N") << '\t'
           << (node->type == NODE_MEMORY ? std::to_string(node->wlatency) : "\\N") << '\t'
           << (node->type == NODE_MEMORY ? tsv(node->extraInfo) : "\\N") << '\t'
           << (node->clock ? std::to_string(node->clock->id) : "\\N") << '\t'
           << (node->regNext ? std::to_string(node->regNext->id) : "\\N") << '\t'
           << static_cast<int>(node->status) << '\t' << tsv(node->sourceOriginRole) << '\t'
           << (node->sourceKind == Node::SourceKind::None ? "\\N" :
               node->sourceKind == Node::SourceKind::MemoryReadAddress ? "memory-read-address" : "when-condition") << '\t'
           << node->sourceLine << '\t' << node->sourceOwnerId << '\n';
  }

  size_t actionId = 0;
  const auto writeAction = [&](Node* owner, const char* actionKind, Node* port, const char* portKind,
                               const char* memberRole, Node* member, const ENode* root, const ENode* lvalue,
                               size_t assignmentIndex, const char* evidence) {
    const auto ownerPath = jsonArray(owner->identityPath(), jsonString);
    actions << ++actionId << '\t' << owner->id << '\t' << tsv(ownerPath) << '\t' << nativeKind(owner->type) << '\t'
            << actionKind << '\t' << (port ? std::to_string(port->id) : "\\N") << '\t' << portKind << '\t'
            << memberRole << '\t' << (member ? std::to_string(member->id) : "\\N") << '\t'
            << (member ? std::to_string(member->width) : "\\N") << '\t'
            << (member ? (member->sign ? "true" : "false") : "\\N") << '\t'
            << (member ? tsv(integers(member->dimension)) : "\\N") << '\t'
            << (port && port->clock ? std::to_string(port->clock->id) : "\\N") << '\t'
            << tsv(inventoryExpression(root)) << '\t' << tsv(inventoryExpression(lvalue)) << '\t'
            << assignmentIndex << '\t' << evidence << '\n';
  };

  for (const auto& [id, owner] : stateOwners) {
    if (owner->type == NODE_REG_SRC) {
      Node* next = owner->regNext;
      if (!next) {
        writeAction(owner, "update", nullptr, "register-update", "missing-next", nullptr, nullptr, nullptr, 0,
                    "missing-native-state-pair");
      } else {
        for (size_t index = 0; index < next->assignTree.size(); ++index) {
          const ExpTree* tree = next->assignTree[index];
          writeAction(owner, "update", nullptr, "register-update", "next-assignment", next,
                      tree ? tree->getRoot() : nullptr, tree ? tree->getlval() : nullptr, index,
                      "regsrc-regnext-assignment-tree");
        }
      }
      if (owner->resetTree) {
        const ExpTree* tree = owner->resetTree;
        writeAction(owner, "reset", nullptr, "register-reset", "reset-tree", owner,
                    tree->getRoot(), tree->getlval(), 0, "native-reset-tree");
      }
      continue;
    }
    for (size_t index = 0; index < owner->member.size(); ++index) {
      Node* port = owner->member[index];
      if (!port || port->status == DEAD_NODE || port->status == SPLITTED_NODE) continue;
      const char* portKind = nativeKind(port->type);
      const char* boundaryKind = port->type == NODE_READWRITER ? "shared-port" :
          port->type == NODE_READER ? "read-port" : "write-port";
      writeAction(owner, boundaryKind, port, portKind, "port-boundary", port,
                  port->memTree ? port->memTree->getRoot() : nullptr,
                  port->memTree ? port->memTree->getlval() : nullptr, index,
                  "live-memory-owner-member");
      for (int role = 0; role < (port->type == NODE_READWRITER ? READWRITER_MEMBER_NUM :
                                 port->type == NODE_READER ? READER_MEMBER_NUM : WRITER_MEMBER_NUM); ++role) {
        Node* member = static_cast<size_t>(role) < port->member.size()
            ? port->member[static_cast<size_t>(role)] : nullptr;
        if (!member) continue;
        const char* memberRole = port->type == NODE_READWRITER
            ? (role == READWRITER_ADDR ? "address" : role == READWRITER_EN ? "enable" :
               role == READWRITER_CLK ? "clock" : role == READWRITER_RDATA ? "read-data" :
               role == READWRITER_WDATA ? "write-data" : role == READWRITER_WMASK ? "write-mask" : "write-mode")
            : port->type == NODE_READER
            ? (role == READER_ADDR ? "address" : role == READER_EN ? "enable" :
               role == READER_CLK ? "clock" : "read-data")
            : (role == WRITER_ADDR ? "address" : role == WRITER_EN ? "enable" :
               role == WRITER_CLK ? "clock" : role == WRITER_DATA ? "write-data" : "write-mask");
        const char* actionKind = port->type == NODE_READWRITER ? "shared-port-member" :
            port->type == NODE_READER ? "read-port-member" : "write-port-member";
        writeAction(owner, actionKind,
                    port, portKind, memberRole, member, nullptr, nullptr, index, "live-memory-port-member");
      }
      for (size_t treeIndex = 0; treeIndex < port->assignTree.size(); ++treeIndex) {
        const ExpTree* tree = port->assignTree[treeIndex];
        writeAction(owner, "port-assignment", port, portKind, "assignment-tree", port,
                    tree ? tree->getRoot() : nullptr, tree ? tree->getlval() : nullptr,
                    treeIndex, "live-memory-port-assignment-tree");
        std::vector<const ENode*> pending{tree ? tree->getRoot() : nullptr};
        std::unordered_set<const ENode*> visited;
        while (!pending.empty()) {
          const ENode* current = pending.back();
          pending.pop_back();
          if (!current || !visited.insert(current).second) continue;
          if (current->memoryNode == owner &&
              (current->opType == OP_READ_MEM || current->opType == OP_WRITE_MEM)) {
            writeAction(owner, current->opType == OP_READ_MEM ? "read-access" : "write-access",
                        port, portKind, "memory-expression", current->memoryNode,
                        current, tree ? tree->getlval() : nullptr, treeIndex,
                        "live-memory-port-expression-tree");
          }
          pending.insert(pending.end(), current->child.begin(), current->child.end());
        }
      }
    }
  }
  std::unordered_map<int, Node*> registerSources;
  for (Node* state : graph.regsrc) {
    if (state && state->status != DEAD_NODE && state->status != CONSTANT_NODE &&
        state->status != SPLITTED_NODE)
      registerSources.emplace(state->id, state);
  }
  for (Node* consumer : liveNodes(graph)) {
    const auto scanTree = [&](const ExpTree* tree, const char* treeKind, size_t treeIndex) {
      if (!tree) return;
      std::vector<const ENode*> pending{tree->getRoot()};
      std::unordered_set<const ENode*> visited;
      while (!pending.empty()) {
        const ENode* expression = pending.back();
        pending.pop_back();
        if (!expression || !visited.insert(expression).second) continue;
        if (expression->nodePtr) {
          Node* source = expression->nodePtr;
          const auto state = registerSources.find(source->id);
          const bool selfUpdate = consumer->type == NODE_REG_DST && consumer->regNext == source;
          const bool selfReset = consumer->type == NODE_REG_SRC && consumer == source;
          if (state != registerSources.end() && !selfUpdate && !selfReset) {
            writeAction(source, "read-reference", consumer, treeKind, "register-current",
                        source, expression, nullptr, treeIndex, "live-expression-reference");
          }
        }
        pending.insert(pending.end(), expression->child.begin(), expression->child.end());
      }
    };
    if (consumer->type == NODE_REG_DST) {
      for (size_t index = 0; index < consumer->assignTree.size(); ++index)
        scanTree(consumer->assignTree[index], "register-next", index);
    } else {
      for (size_t index = 0; index < consumer->assignTree.size(); ++index)
        scanTree(consumer->assignTree[index], "assignTree", index);
      scanTree(consumer->resetTree, "resetTree", 0);
      scanTree(consumer->memTree, "memTree", 0);
    }
  }
  states << "#footer\t{\"complete\":true,\"rowCount\":" << stateOwners.size() << "}\n";
  actions << "#footer\t{\"complete\":true,\"rowCount\":" << actionId << "}\n";
  checkedInventoryStream(states, statePath);
  checkedInventoryStream(actions, actionPath);
}

struct SemanticNodeExchange::Impl {
  struct Lineage {
    int parent, child;
    std::vector<int> coordinates;
    const char* relation = "split";
  };
  struct Journal {
    std::map<int, SemanticNodeDefinition> beforeNodes, afterNodes;
    std::map<int, SemanticConnectionDefinition> beforeConnections, afterConnections;
    std::map<int, unsigned char> afterConnectionReasons;
    std::vector<Lineage> lineage;
    std::set<std::string> reasons;
    size_t afterNodeCount = 0, afterConnectionCount = 0;
    SemanticNodeSnapshot coverageSummary;
  };

  class graph& graph;
  std::filesystem::path directory;
  std::string mode, runId, sessionId, inputSha256;
  SemanticNodeExchangePass pass;
  SemanticNodeSnapshot before;
  std::map<SemanticConnectionDefinition, int> connectionIds;
  int nextConnectionId = 1;
  std::set<int> dirty;
  std::set<std::tuple<int, int, std::string>> orphanedReferences;
  std::vector<Lineage> lineage;
  std::set<std::string> reasons;
  std::unique_ptr<Journal> journal;
  std::vector<unsigned char> deleted;
  std::vector<std::string> deletionReasons{std::string()};
  using IndexedConnection = std::pair<const SemanticConnectionDefinition, int>;
  std::vector<const SemanticNodeDefinition*> originalNodes;
  std::vector<size_t> incidentOffsets;
  std::vector<const IndexedConnection*> incidentConnections, removedConnections;
  std::vector<unsigned char> removedConnectionReasons;
  std::vector<std::pair<Node*, int>> removedNodes;
  std::map<std::string, size_t> incompleteConnections;
  std::vector<Node*> beforeLiveNodes;
  std::ofstream decisions;
  std::ofstream mutations;
  size_t decisionCount = 0;
  size_t mutationCount = 0;
  bool recorded = false;
  bool finished = false;

  Impl(class graph& source, const std::string& path, const std::string& exportMode,
       const std::string& inputHash, const SemanticNodeExchangePass& passInfo) : graph(source), directory(path),
       mode(exportMode), inputSha256(inputHash), pass(passInfo) {
    if (mode != "snapshot" && mode != "trace" && mode != "preparation")
      throw std::invalid_argument("Invalid SemanticNode exchange mode");
    if (pass.name.empty() || pass.instance.empty() || pass.beforeStage.empty() || pass.afterStage.empty())
      throw std::invalid_argument("Invalid SemanticNode exchange pass identity");
    if (path.empty()) throw std::invalid_argument("SemanticNode exchange directory is empty");
    if (graph.name.empty()) throw std::invalid_argument("SemanticNode exchange graph identity is empty");
    if (!inputHash.empty() && (inputHash.size() != 64 ||
        inputHash.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos))
      throw std::invalid_argument("SemanticNode exchange input SHA256 must contain 64 hexadecimal characters");
    std::filesystem::create_directories(directory);
    for (const char* artifact : {"evolution.tsv", "after.nodes.tsv", "after.connections.tsv",
                                 "native-mutations.jsonl", "summary.json"})
      std::filesystem::remove(directory / artifact);
    static unsigned long long sessionCounter = 0;
    const auto now = std::chrono::system_clock::now().time_since_epoch().count();
    if (graph.semanticNodeRunId.empty())
      graph.semanticNodeRunId = "gsim-" + std::to_string(getpid()) + '-' + std::to_string(now);
    runId = graph.semanticNodeRunId;
    sessionId = runId + '-' + std::to_string(++sessionCounter);
    if (mode == "trace" || mode == "preparation") {
      before = SemanticNodeSnapshot::capture(graph);
      assignConnectionIds(before);
      writeSnapshot(before, "before.", pass.beforeStage, sessionId + "-before");
      if (pass.beforeStage == "Init" && mode == "trace" && !globalConfig.InitSourceTraceDirectory.empty())
        writeInitNodeOrigins();
      if (mode == "trace" && pass.deleteOnly) {
        indexDeletionBoundaries();
        decisions.open(directory / "decisions.pending");
        if (!decisions) throw std::runtime_error("Cannot open native DCE decision spool");
      } else if (mode == "trace" && pass.name != "splitArray") {
        mutations.open(directory / "native-mutations.jsonl");
        checkFile(mutations);
        mutations << "{\"record\":\"header\"," << namespaceJson("gsim.native-node-mutations.v1")
                  << ",\"pass_instance\":" << jsonString(pass.instance)
                  << ",\"before_snapshot_id\":" << jsonString(sessionId + "-before")
                  << ",\"after_snapshot_id\":" << jsonString(sessionId + "-after") << "}\n";
      }
    }
  }

  void writeInitNodeOrigins() const {
    std::ofstream out(std::filesystem::path(globalConfig.InitSourceTraceDirectory) / "init-node-origins.tsv");
    if (!out) throw std::runtime_error("Cannot open GSIM input origin inventory");
    out << "#meta\t{" << namespaceJson("gsim.init-node-origins.v1")
        << ",\"snapshot_id\":" << jsonString(sessionId + "-before")
        << ",\"input_sha256\":" << jsonString(inputSha256) << "}\n"
        << "node_id\tsource_path_json\tscope_depth\tsource_line\tnative_kind\tsource_kind\tsource_owner_id"
           "\tstate_pair_id\tlowered_from_id\n";
    std::map<int, int> replacements;
    for (const auto& replacement : graph.sourceReplacements)
      replacements.emplace(replacement.replacementId, replacement.originalId);
    size_t count = 0;
    for (const auto* node : liveNodes(graph)) {
      if (!before.nodes.count(node->id)) continue;
      ++count;
      const int line = node->sourceLine >= 0 ? node->sourceLine : node->lineno;
      const char* kind = node->sourceKind == Node::SourceKind::WhenCondition ? "when-condition" :
                         node->sourceKind == Node::SourceKind::MemoryReadAddress ? "memory-read-address" :
                         node->sourceEffectKind.empty() ? "declaration" : node->sourceEffectKind.c_str();
      const auto replaced = replacements.find(node->id);
      out << node->id << '\t' << tsv(jsonArray(node->semanticPath, jsonString)) << '\t'
          << node->semanticScopeDepth << '\t' << (line > 0 ? std::to_string(line) : "\\N") << '\t'
          << nativeKind(node->type) << '\t' << kind << '\t'
          << (node->sourceOwnerId >= 0 ? std::to_string(node->sourceOwnerId) : "\\N") << '\t'
          << (node->regNext ? std::to_string(node->regNext->id) : "\\N") << '\t'
          << (replaced == replacements.end() ? "\\N" : std::to_string(replaced->second)) << '\n';
    }
    if (count != before.nodes.size()) throw std::logic_error("GSIM input origins do not match the Init snapshot");
    out << "#footer\t{\"complete\":true,\"rowCount\":" << count << "}\n";
    out.close();
    if (!out) throw std::runtime_error("Cannot finish GSIM input origin inventory");
  }

  template<typename Apply>
  static void incidentNodes(const SemanticConnectionDefinition& edge, Apply apply) {
    apply(edge.target);
    if (edge.source >= 0 && edge.source != edge.target) apply(edge.source);
    for (const int candidate : edge.candidates)
      if (candidate != edge.target && candidate != edge.source) apply(candidate);
  }

  template<typename Apply>
  static void incompleteKinds(const SemanticConnectionDefinition& edge, Apply apply) {
    if (edge.resolution != "unresolved") return;
    apply(edge.kind);
    if (edge.kind == "unknown") {
      apply("dependency");
      if (edge.reason == "unsupported_active_memory_operation") {
        apply("storage_read");
        apply("storage_write");
      }
    }
  }

  void indexDeletionBoundaries() {
    const size_t capacity = before.nodes.empty() ? 0 : static_cast<size_t>(before.nodes.rbegin()->first) + 1;
    originalNodes.resize(capacity);
    for (const auto& node : before.nodes) originalNodes[node.first] = &node.second;
    beforeLiveNodes.resize(capacity);
    const auto record = [&](Node* node) {
      if (node && originalNode(node->id))
        beforeLiveNodes[node->id] = node;
    };
    for (Node* node : graph.allNodes) record(node);
    for (Node* node : graph.memory) record(node);
    for (Node* node : graph.external) record(node);
    for (const auto& entry : graph.splitArraySources())
      for (Node* node : entry.second) record(node);
    for (const auto& slice : graph.bitSliceSources) record(slice.member);
    deleted.resize(capacity);
    incidentOffsets.resize(capacity + 1);
    removedConnectionReasons.resize(nextConnectionId);
    for (const char* kind : connectionKinds) incompleteConnections.emplace(kind, 0);
    for (const auto& entry : connectionIds) {
      incidentNodes(entry.first, [&](int node) { ++incidentOffsets.at(static_cast<size_t>(node) + 1); });
      incompleteKinds(entry.first, [&](const std::string& kind) { ++incompleteConnections.at(kind); });
    }
    for (size_t i = 1; i < incidentOffsets.size(); ++i) incidentOffsets[i] += incidentOffsets[i - 1];
    incidentConnections.resize(incidentOffsets.back());
    for (const auto& entry : connectionIds)
      incidentNodes(entry.first, [&](int node) { incidentConnections[incidentOffsets[node]++] = &entry; });
    for (size_t i = incidentOffsets.size(); i-- > 1;) incidentOffsets[i] = incidentOffsets[i - 1];
    incidentOffsets[0] = 0;
  }

  bool originalNode(int id) const {
    return id >= 0 && static_cast<size_t>(id) < originalNodes.size() && originalNodes[id];
  }

  ~Impl() {
    decisions.close();
    std::error_code ignored;
    std::filesystem::remove(directory / "decisions.pending", ignored);
  }

  void assignConnectionIds(const SemanticNodeSnapshot& snapshot) {
    for (const auto& edge : snapshot.connections)
      if (!connectionIds.count(edge)) connectionIds.emplace(edge, nextConnectionId++);
  }

  std::string namespaceJson(const char* schema = "semantic-node-exchange.v1") const {
    return "\"schema\":" + jsonString(schema) + ",\"engine\":\"gsim\",\"run_id\":" +
        jsonString(runId) + ",\"graph_id\":" + jsonString(graph.name) +
        ",\"exchange_session_id\":" + jsonString(sessionId);
  }

  std::string snapshotMetadata(const std::string& stage, const std::string& snapshotId) const {
    std::string metadata = namespaceJson() + ",\"snapshot_id\":" + jsonString(snapshotId) +
        ",\"root_name\":" + jsonString(graph.name) + ",\"stage\":" + jsonString(stage) +
        ",\"pass_instance\":" + jsonString(pass.instance) +
        ",\"producer_version\":" + jsonString(GSIM_VERSION);
    if (!inputSha256.empty()) metadata += ",\"input_identity\":{\"sha256\":" + jsonString(inputSha256) + '}';
    return metadata;
  }

  void writeSnapshot(const SemanticNodeSnapshot& snapshot, const std::string& prefix,
                     const std::string& stage, const std::string& snapshotId) {
    const auto metadata = snapshotMetadata(stage, snapshotId);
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

    // Typed data and producer-recorded geometry are versioned sidecars. Keep
    // the established public Node identity/connection table schema unchanged.
    std::ofstream details(directory / (prefix + "node-details.tsv"));
    if (!details) throw std::runtime_error("Cannot open native Node detail sidecar");
    details << "#meta\t{" << metadata << ",\"detail_schema\":\"gsim.node-details.v1\",\"table\":\"node-details\"}\n"
            << "node_id\tnative_kind\twidth\tsigned\tshape_json\tclock_node_id\tstate_pair_node_id\tnative_status\tused_width\tassignment_count\n";
    size_t detailCount = 0;
    for (Node* node : liveNodes(graph)) {
      if (!snapshot.nodes.count(node->id)) continue;
      details << node->id << '\t' << nativeKind(node->type) << '\t' << node->width << '\t'
              << (node->sign ? "true" : "false") << '\t' << integers(node->dimension) << '\t'
              << (node->clock ? std::to_string(node->clock->id) : "\\N") << '\t'
              << (node->regNext ? std::to_string(node->regNext->id) : "\\N") << '\t'
              << static_cast<int>(node->status) << '\t' << node->usedBit << '\t'
              << node->assignTree.size() << '\n';
      ++detailCount;
    }
    if (detailCount != snapshot.nodes.size())
      throw std::logic_error("Native Node detail sidecar does not cover the snapshot");
    details << "#footer\t{\"complete\":true,\"rowCount\":" << detailCount << "}\n";
    details.close();
    checkFile(details);

    std::ofstream slices(directory / (prefix + "bit-slices.tsv"));
    if (!slices) throw std::runtime_error("Cannot open native bit slice sidecar");
    slices << "#meta\t{" << namespaceJson("semantic-node-bit-slices.v1")
           << metadata.substr(namespaceJson().size()) << ",\"session_id\":" << jsonString(sessionId)
           << ",\"table\":\"bit-slices\"}\n"
           << "before_node_id\tafter_node_id\tlow\twidth\n";
    for (const auto& slice : graph.bitSliceSources) {
      slices << slice.parent->id << '\t' << slice.member->id << '\t' << slice.low << '\t'
             << slice.high - slice.low + 1 << '\n';
    }
    slices << "#footer\t{\"complete\":true,\"rowCount\":" << graph.bitSliceSources.size() << "}\n";
    slices.close();
    checkFile(slices);
  }

  void writeDirectedEdges(const SemanticNodeSnapshot& snapshot, const std::string& metadata) {
    std::ofstream edges(directory / "edges.tsv");
    checkFile(edges);
    edges << "#meta\t{" << metadata << ",\"table\":\"edges\",\"relation\":\"resolved_dependency\"}\n"
          << "src_id\tdst_id\n";
    size_t edgeCount = 0;
    for (const auto& connection : snapshot.connections) {
      if (connection.kind != "dependency" || connection.resolution != "resolved") continue;
      edges << connection.source << '\t' << connection.target << '\n';
      ++edgeCount;
    }
    edges << "#footer\t{\"complete\":true,\"rowCount\":" << edgeCount << "}\n";
    edges.close();
    checkFile(edges);

    std::ofstream native(directory / "native-adjacency.tsv");
    checkFile(native);
    native << "#meta\t{" << metadata << ",\"table\":\"native-adjacency\",\"relation\":\"node_next\"}\n"
           << "src_id\tdst_id\n";
    std::vector<int> targets;
    size_t nativeCount = 0;
    for (Node* source : liveNodes(graph)) {
      targets.clear();
      for (const Node* target : source->next)
        if (snapshot.nodes.count(target->id)) targets.push_back(target->id);
      std::sort(targets.begin(), targets.end());
      for (int target : targets) native << source->id << '\t' << target << '\n';
      nativeCount += targets.size();
    }
    native << "#footer\t{\"complete\":true,\"rowCount\":" << nativeCount << "}\n";
    native.close();
    checkFile(native);
  }

  void writeSynchronousResetReads(const SemanticNodeSnapshot& snapshot, const std::string& metadata) {
    std::ofstream out(directory / "synchronous-reset-reads.tsv");
    checkFile(out);
    out << "#meta\t{" << metadata << ",\"table\":\"synchronous-reset-reads\"}\n"
        << "src_id\tcurrent_id\tnext_id\n";
    std::set<std::tuple<int, int, int>> rows;
    for (const Node* current : liveNodes(graph)) {
      if (current->type != NODE_REG_SRC || current->reset != UINTRESET || !current->resetTree) continue;
      const Node* next = current->regNext;
      if (!next || next->type != NODE_REG_DST || next->regNext != current ||
          next->status != VALID_NODE || !snapshot.nodes.count(next->id)) continue;
      ENode* root = current->resetTree->getRoot();
      if (!root || root->opType != OP_RESET) continue;
      std::set<Node*> inputs;
      getENodeRelyNodes(root, inputs);
      for (const Node* source : inputs)
        if (snapshot.connections.count({source->id, current->id, "dependency", "resolved", {}, {}}))
          rows.emplace(source->id, current->id, next->id);
    }
    for (const auto& [source, current, next] : rows) out << source << '\t' << current << '\t' << next << '\n';
    out << "#footer\t{\"complete\":true,\"rowCount\":" << rows.size() << "}\n";
    out.close();
    checkFile(out);
  }

  void touch(Node* node, const char* reason) {
    if (finished || recorded) throw std::logic_error("SemanticNode exchange transaction is already committed");
    if (mode != "trace") return;
    if (pass.deleteOnly) throw std::logic_error("DCE cannot replace a public Node");
    if (!node || !reason || !*reason) throw std::invalid_argument("Invalid native SemanticNode touch");
    dirty.insert(node->id);
    reasons.insert(reason);
  }

  void split(Node* parent, const std::vector<Node*>& members, const char* reason) {
    if (pass.deleteOnly) throw std::logic_error("DCE cannot split a public Node");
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

  void mutation(const char* action, const char* reason, Node* owner, const std::string& detail = {}) {
    if (!mutations.is_open()) return;
    mutations << "{\"record\":\"mutation\",\"seq\":" << ++mutationCount
              << ",\"action\":" << jsonString(action) << ",\"reason\":" << jsonString(reason)
              << ",\"node_id\":" << owner->id << detail << "}\n";
    checkFile(mutations);
  }

  void bitSlice(Node* parent, Node* member, int low, int width) {
    touch(parent, "bit_slice");
    touch(member, "bit_slice");
    if (mode != "trace") return;
    lineage.push_back({parent->id, member->id, {}});
    mutation("split", "bit_slice", parent, ",\"member_node_id\":" + std::to_string(member->id) +
             ",\"low\":" + std::to_string(low) + ",\"width\":" + std::to_string(width));
  }

  void merge(Node* node, Node* representative, const char* reason) {
    touch(node, reason);
    touch(representative, reason);
    if (mode != "trace") return;
    lineage.push_back({node->id, representative->id, {}, "merge"});
    mutation("merge", reason, node, ",\"representative_node_id\":" + std::to_string(representative->id));
  }

  void retire(Node* node, const char* reason) {
    touch(node, reason);
    mutation("retire", reason, node);
  }

  void nodeProperty(Node* node, const char* reason, int previous, int current) {
    if (previous != current) {
      mutation("property", reason, node, ",\"before\":" + std::to_string(previous) +
               ",\"after\":" + std::to_string(current));
    }
  }

  void lowerConstant(Node* node, const char* reason, const char* literal) {
    touch(node, reason);
    mutation("constant", reason, node, ",\"literal\":" + jsonString(literal) +
             ",\"width\":" + std::to_string(node->width));
  }

  static std::string expressionRef(const ENode* expression) {
    if (!expression) return "null";
    return "{\"expression_id\":" + std::to_string(expression->id) +
           ",\"op\":" + std::to_string(expression->opType) +
           ",\"node_id\":" + (expression->nodePtr ? std::to_string(expression->nodePtr->id) : "null") +
           ",\"width\":" + std::to_string(expression->width) + '}';
  }

  void foldExpression(Node* owner, const char* reason, const ENode* expression, int replacementOp,
                      const char* literal) {
    touch(owner, reason);
    if (!mutations.is_open()) return;
    mutation("update_expression", reason, owner, ",\"before_expression\":" + expressionRef(expression) +
             ",\"after_op\":" + std::to_string(replacementOp) +
             (literal ? ",\"literal\":" + jsonString(literal) : ""));
  }

  void rewrite(Node* owner, const char* reason, const ENode* previous, const ENode* current,
               const ENode* parent, int slot) {
    touch(owner, reason);
    if (!mutations.is_open()) return;
    mutation("rewrite", reason, owner, ",\"parent_expression_id\":" +
             (parent ? std::to_string(parent->id) : "null") + ",\"slot\":" + std::to_string(slot) +
             ",\"before_expression\":" + expressionRef(previous) + ",\"after_expression\":" + expressionRef(current));
  }

  void redirect(Node* owner, const char* reason, Node* previous, Node* current, const ENode* expression) {
    touch(owner, reason);
    if (!mutations.is_open()) return;
    mutation("redirect", reason, owner, ",\"expression_id\":" + std::to_string(expression->id) +
             ",\"before_node_id\":" + std::to_string(previous->id) +
             ",\"after_node_id\":" + std::to_string(current->id));
  }

  void recordOrphanedReference(Node* source, Node* owner, const std::string& kind, bool clock) {
    if (!dirty.count(source->id) ||
        (source->status != DEAD_NODE && source->status != SPLITTED_NODE) ||
        !before.connections.count({source->id, owner->id, kind, "resolved", {}, {}})) return;
    if (!orphanedReferences.emplace(source->id, owner->id, kind).second) return;
    const char* reason = clock ? "native_clock_refers_to_retired_node" : "native_operand_refers_to_retired_node";
    touch(owner, reason);
    mutation("unresolved_reference", reason, owner,
             std::string(clock ? ",\"clock_node_id\":" : ",\"source_node_id\":") +
             std::to_string(source->id) + ",\"connection_kind\":" + jsonString(kind));
  }

  void erase(Node* node, const char* reason) {
    if (finished || recorded || !pass.deleteOnly || mode != "trace")
      throw std::logic_error("Invalid native DCE deletion lifecycle");
    if (!node || !originalNode(node->id) || !reason || !*reason)
      throw std::invalid_argument("Invalid native DCE deletion evidence");
    if (static_cast<size_t>(node->id) >= deleted.size()) deleted.resize(static_cast<size_t>(node->id) + 1);
    if (deleted[node->id]) throw std::logic_error("Duplicate native DCE deletion evidence");
    auto found = std::find(deletionReasons.begin(), deletionReasons.end(), reason);
    if (found == deletionReasons.end()) {
      if (deletionReasons.size() >= 256) throw std::logic_error("Too many native DCE deletion reasons");
      deletionReasons.emplace_back(reason);
      found = deletionReasons.end() - 1;
    }
    deleted[node->id] = static_cast<unsigned char>(found - deletionReasons.begin());
    removedNodes.emplace_back(node, node->id);
    for (size_t index = incidentOffsets[node->id]; index != incidentOffsets[node->id + 1]; ++index) {
      const auto* connection = incidentConnections[index];
      auto& reasonIndex = removedConnectionReasons[connection->second];
      if (!reasonIndex) removedConnections.push_back(connection);
      if (!reasonIndex || deleted[node->id] < reasonIndex) reasonIndex = deleted[node->id];
    }
  }

  unsigned char deletionReason(int id) const {
    return id >= 0 && static_cast<size_t>(id) < deleted.size() ? deleted[id] : 0;
  }

  void retain(Node* node, const char* reason, Node* dependency) {
    if (finished || recorded || !pass.deleteOnly || mode != "trace")
      throw std::logic_error("Invalid native DCE retention lifecycle");
    if (!node || !originalNode(node->id) || !reason || !*reason ||
        (dependency && !originalNode(dependency->id)))
      throw std::invalid_argument("Invalid native DCE retention evidence");
    decisions << "decision\t0\t" << ++decisionCount << "\t\\N\t" << tsv(reason)
              << "\tnode\tbefore\t" << node->id << '\t'
              << tsv("{\"pass\":" + jsonString(pass.name) +
                     ",\"outcome\":\"retain\",\"blocker_node_ids\":" +
                     (dependency ? "[" + std::to_string(dependency->id) + "]" : "[]") + '}') << '\n';
    checkFile(decisions);
  }

  Journal commitDeletion() {
    Journal result;
    result.afterNodeCount = before.nodes.size() - removedNodes.size();
    result.afterConnectionCount = before.connections.size() - removedConnections.size();
    result.coverageSummary.coverage = before.coverage;
    for (const auto& deletion : removedNodes) {
      if (deletion.first->id != deletion.second || deletion.first->status != DEAD_NODE)
        throw std::logic_error("Native DCE deletion did not retire its original Node");
      result.beforeNodes.emplace(deletion.second, *originalNodes[deletion.second]);
    }
    std::map<SemanticConnectionDefinition, unsigned char> exposed;
    const auto markExposed = [&](SemanticConnectionDefinition edge, unsigned char reason) {
      const auto [entry, inserted] = exposed.emplace(std::move(edge), reason);
      if (!inserted) entry->second = std::min(entry->second, reason);
    };
    for (const auto* connection : removedConnections) {
      result.beforeConnections.emplace(connection->second, connection->first);
      const auto& edge = connection->first;
      auto& coverage = result.coverageSummary.coverage.at(edge.kind);
      if (edge.resolution == "resolved") --coverage.resolved;
      else --coverage.unresolved;
      incompleteKinds(edge, [&](const std::string& kind) { --incompleteConnections.at(kind); });
      if (deletionReason(edge.target)) continue;
      if (edge.resolution == "resolved" && deletionReason(edge.source)) {
        const Node* target = beforeLiveNodes.at(edge.target);
        if (!target) throw std::logic_error("DCE connection target has no original Node");
        // DCE updates scheduling and storage membership but preserves native
        // clock operands, including those on unscheduled constant registers.
        if (target->clock && target->clock->id == edge.source &&
            edge.kind == (target->type == NODE_EXT ? "external_binding" : "dependency")) {
          markExposed({-1, edge.target, edge.kind, "unresolved", {}, "native_reference_outside_live_inventory"},
                      deletionReason(edge.source));
        }
      } else if (edge.resolution == "unresolved") {
        auto pruned = edge;
        pruned.candidates.erase(std::remove_if(pruned.candidates.begin(), pruned.candidates.end(),
            [&](int candidate) { return deletionReason(candidate) != 0; }), pruned.candidates.end());
        markExposed(std::move(pruned), removedConnectionReasons.at(connection->second));
      }
    }
    for (const auto& [edge, reason] : exposed) {
      const auto existing = connectionIds.find(edge);
      if (existing != connectionIds.end() && !removedConnectionReasons.at(existing->second)) continue;
      if (existing != connectionIds.end())
        throw std::logic_error("DCE would reuse a retired connection identity");
      const int id = nextConnectionId++;
      connectionIds.emplace(edge, id);
      result.afterConnections.emplace(id, edge);
      result.afterConnectionReasons.emplace(id, reason);
      ++result.afterConnectionCount;
      ++result.coverageSummary.coverage.at(edge.kind).unresolved;
      incompleteKinds(edge, [&](const std::string& kind) { ++incompleteConnections.at(kind); });
    }
    for (auto& entry : result.coverageSummary.coverage)
      entry.second.complete = incompleteConnections.at(entry.first) == 0;
    return result;
  }

  Journal commit(const SemanticNodeSnapshot& actual) {
    Journal journal;
    journal.afterNodeCount = actual.nodes.size();
    journal.afterConnectionCount = actual.connections.size();
    journal.coverageSummary.coverage = actual.coverage;
    journal.reasons = reasons;
    if (pass.deleteOnly) {
      for (const auto& entry : actual.nodes) {
        const auto original = before.nodes.find(entry.first);
        if (original == before.nodes.end() || !(original->second == entry.second))
          throw std::logic_error("DCE added or changed the identity of a surviving public Node");
        if (deletionReason(entry.first)) throw std::logic_error("Native DCE deletion left a live public Node");
      }
    }
    for (const auto& entry : before.nodes) {
      const auto after = actual.nodes.find(entry.first);
      if (after == actual.nodes.end() || !(after->second == entry.second)) {
        if (!dirty.count(entry.first) && !deletionReason(entry.first))
          throw std::logic_error("Public Node changed without native rewrite evidence");
      }
      if (dirty.count(entry.first) || deletionReason(entry.first)) journal.beforeNodes.emplace(entry);
    }
    for (const auto& entry : actual.nodes) {
      if (!before.nodes.count(entry.first) && !dirty.count(entry.first))
        throw std::logic_error("Public Node added without native rewrite evidence");
      if (dirty.count(entry.first)) journal.afterNodes.emplace(entry);
    }
    const auto evidence = [&](const SemanticConnectionDefinition& edge) {
      if (pass.deleteOnly) {
        if (deletionReason(edge.target) || deletionReason(edge.source)) return true;
        for (const int candidate : edge.candidates) if (deletionReason(candidate)) return true;
        return false;
      }
      if (dirty.count(edge.target) || (edge.source >= 0 && dirty.count(edge.source))) return true;
      for (const int candidate : edge.candidates) if (dirty.count(candidate)) return true;
      return false;
    };
    for (const auto& edge : before.connections) {
      if (actual.connections.count(edge)) continue;
      if (!evidence(edge)) throw std::logic_error(pass.instance +
          ": public connection removed without native rewrite evidence: " + connectionJson(0, edge));
      journal.beforeConnections.emplace(connectionIds.at(edge), edge);
    }
    assignConnectionIds(actual);
    for (const auto& edge : actual.connections) {
      if (before.connections.count(edge)) continue;
      if (pass.deleteOnly) throw std::logic_error("DCE introduced an unexplained public connection");
      if (!evidence(edge)) throw std::logic_error(pass.instance +
          ": public connection added without native rewrite evidence: " + connectionJson(0, edge));
      journal.afterConnections.emplace(connectionIds.at(edge), edge);
    }
    for (const auto& relation : lineage) {
      if (std::string_view(relation.relation) == "merge" && !actual.nodes.count(relation.child))
        continue; // Intermediate representatives are preserved in the ordered native mutation stream.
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
    if (nodes != actual.nodes || connections != actual.connections) {
      const auto expected = std::mismatch(connections.begin(), connections.end(),
                                          actual.connections.begin(), actual.connections.end());
      throw std::logic_error(pass.instance + ": native journal replay mismatch, nodes " +
          std::to_string(nodes.size()) + "/" + std::to_string(actual.nodes.size()) + ", connections " +
          std::to_string(connections.size()) + "/" + std::to_string(actual.connections.size()) +
          "; first replay " + (expected.first == connections.end() ? "none" : connectionJson(0, *expected.first)) +
          "; first actual " + (expected.second == actual.connections.end() ? "none" : connectionJson(0, *expected.second)));
    }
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
    std::string header = '{' + namespaceJson() + ",\"pass\":" + jsonString(pass.name) +
        ",\"pass_instance\":" + jsonString(pass.instance) + ",\"mode\":\"trace\","
        "\"root_name\":" + jsonString(graph.name) + ",\"before_snapshot_id\":" +
        jsonString(sessionId + "-before") + ",\"after_snapshot_id\":" + jsonString(sessionId + "-after") +
        ",\"producer_version\":" + jsonString(GSIM_VERSION) +
        ",\"connection_scope\":\"active-named-boundaries\"";
    if (!inputSha256.empty()) header += ",\"input_identity\":{\"sha256\":" + jsonString(inputSha256) + '}';
    row("header", {}, {}, nullptr, nullptr, -1, header + '}');
    if (pass.deleteOnly) {
      decisions.close();
      if (decisions.fail()) throw std::runtime_error("Cannot finish native DCE decisions");
      std::ifstream input(directory / "decisions.pending");
      if (!input) throw std::runtime_error("Cannot read native DCE decisions");
      if (decisionCount) output << input.rdbuf();
      ordinal = static_cast<unsigned>(decisionCount + 1);
      const auto edgeReason = [&](const SemanticConnectionDefinition& edge) {
        unsigned char reason = deletionReason(edge.target);
        const auto add = [&](int id) {
          const unsigned char candidate = deletionReason(id);
          if (candidate && (!reason || candidate < reason)) reason = candidate;
        };
        add(edge.source);
        for (const int candidate : edge.candidates) add(candidate);
        return reason;
      };
      for (size_t reason = 1; reason < deletionReasons.size(); ++reason) {
        ++seq;
        ordinal = 0;
        const bool exposesConnection = std::any_of(journal.afterConnectionReasons.begin(),
            journal.afterConnectionReasons.end(), [&](const auto& entry) { return entry.second == reason; });
        row("event", exposesConnection ? "replace" : "delete", deletionReasons[reason], nullptr, nullptr, -1,
            "{\"pass\":" + jsonString(pass.name) + '}');
        for (const auto& entry : journal.beforeNodes)
          if (deletionReason(entry.first) == reason)
            row("edit", {}, {}, "node", "before", entry.first, nodeJson(entry.second));
        for (const auto& entry : journal.beforeConnections)
          if (edgeReason(entry.second) == reason)
            row("edit", {}, {}, "connection", "before", entry.first, connectionJson(entry.first, entry.second));
        for (const auto& entry : journal.afterConnections)
          if (journal.afterConnectionReasons.at(entry.first) == reason)
            row("edit", {}, {}, "connection", "after", entry.first, connectionJson(entry.first, entry.second));
      }
    }
    const size_t beforeCount = journal.beforeNodes.size() + journal.beforeConnections.size();
    const size_t afterCount = journal.afterNodes.size() + journal.afterConnections.size();
    if (!pass.deleteOnly && (beforeCount || afterCount)) {
      seq = 1;
      ordinal = 0;
      const std::string action = !beforeCount ? "add" : !afterCount ? "delete" : "replace";
      const std::vector<std::string> eventReasons(journal.reasons.begin(), journal.reasons.end());
      row("event", action, pass.name == "splitArray" ? "split_array_native_rewrites" : "native_node_rewrites",
          nullptr, nullptr, -1,
          "{\"pass\":" + jsonString(pass.name) + ",\"reasons\":" + jsonArray(eventReasons, jsonString) + '}');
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
            ",\"relation\":" + jsonString(relation.relation) +
            ",\"coordinates\":" + integers(relation.coordinates) + '}');
    }
    row("footer", {}, {}, nullptr, nullptr, -1,
        "{\"complete\":true,\"replayComplete\":true,\"eventCount\":" + std::to_string(seq) +
        ",\"decisionCount\":" + std::to_string(decisionCount) +
        ",\"beforeNodeCount\":" + std::to_string(before.nodes.size()) +
        ",\"beforeConnectionCount\":" + std::to_string(before.connections.size()) +
        ",\"afterNodeCount\":" + std::to_string(journal.afterNodeCount) +
        ",\"afterConnectionCount\":" + std::to_string(journal.afterConnectionCount) +
        ",\"nodeInventoryComplete\":true,\"connectionCoverage\":" + coverageJson(journal.coverageSummary) + '}');
    output.close();
    checkFile(output);
  }

  void commitPass() {
    if (finished || recorded) throw std::logic_error("Invalid SemanticNode native transaction lifecycle");
    if (mode == "trace") {
      // This journal is fixed inside the producer pass. Export cannot complete
      // missing edits from a later independently captured after snapshot.
      if (pass.deleteOnly) {
        journal = std::make_unique<Journal>(commitDeletion());
      } else {
        const auto committed = BoundaryExtractor(graph,
            [this](Node* source, Node* owner, const std::string& kind, bool clock) {
              recordOrphanedReference(source, owner, kind, clock);
            }).capture();
        journal = std::make_unique<Journal>(commit(committed));
        verify(*journal, committed);
      }
    }
    recorded = true;
  }

  void finishPass() {
    if (finished || !recorded) throw std::logic_error("Native SemanticNode transaction was not committed");
    if (mode == "snapshot") {
      finishSnapshot(pass.afterStage);
      return;
    }
    const auto actualAfter = SemanticNodeSnapshot::capture(graph);
    verify(*journal, actualAfter);
    if (journal->coverageSummary.coverage.size() != actualAfter.coverage.size())
      throw std::logic_error("Native SemanticNode journal lost connection coverage");
    for (const auto& entry : actualAfter.coverage) {
      const auto& expected = journal->coverageSummary.coverage.at(entry.first);
      if (expected.complete != entry.second.complete || expected.resolved != entry.second.resolved ||
          expected.unresolved != entry.second.unresolved)
        throw std::logic_error("Native SemanticNode journal connection coverage disagrees with actual graph");
    }
    writeSnapshot(actualAfter, "after.", pass.afterStage, sessionId + "-after");
    writeJournal(*journal);
    if (mutations.is_open()) {
      mutations << "{\"record\":\"footer\",\"complete\":true,\"mutation_count\":" << mutationCount << "}\n";
      mutations.close();
      checkFile(mutations);
    }
    finished = true;
  }

  void finishPreparation() {
    if (finished || recorded || mode != "preparation")
      throw std::logic_error("Invalid static preparation bridge lifecycle");
    const auto after = SemanticNodeSnapshot::capture(graph);
    if (before.nodes != after.nodes)
      throw std::logic_error("GSIM preparation changed a public Node identity or inventory");
    size_t removed = 0, added = 0;
    for (const auto& edge : before.connections) if (!after.connections.count(edge)) ++removed;
    for (const auto& edge : after.connections) if (!before.connections.count(edge)) ++added;
    assignConnectionIds(after);
    writeSnapshot(after, "after.", pass.afterStage, sessionId + "-after");
    std::ofstream output(directory / "summary.json");
    if (!output) throw std::runtime_error("Cannot open static preparation bridge summary");
    output << '{' << namespaceJson() << ",\"kind\":\"static-preparation-bridge\",\"complete\":true,"
           << "\"root_name\":" << jsonString(graph.name)
           << ",\"producer_version\":" << jsonString(GSIM_VERSION)
           << ",\"pass_instance\":" << jsonString(pass.instance)
           << ",\"before_stage\":" << jsonString(pass.beforeStage)
           << ",\"after_stage\":" << jsonString(pass.afterStage)
           << ",\"before_snapshot_id\":" << jsonString(sessionId + "-before")
           << ",\"after_snapshot_id\":" << jsonString(sessionId + "-after")
           << ",\"nodeIdentityStable\":true,\"newNodeCount\":0,\"deletedNodeCount\":0,\"renamedNodeCount\":0"
           << ",\"beforeNodeCount\":" << before.nodes.size() << ",\"afterNodeCount\":" << after.nodes.size()
           << ",\"connectionsRemoved\":" << removed << ",\"connectionsAdded\":" << added
           << ",\"dce_before_snapshot_is_independent\":true";
    if (!inputSha256.empty()) output << ",\"input_identity\":{\"sha256\":" << jsonString(inputSha256) << '}';
    output << "}\n";
    output.close();
    checkFile(output);
    finished = true;
  }

  void writeRhsSignatures(const std::string& stage, const std::string& namesPath) {
    const bool all = namesPath == "-";
    std::unordered_set<std::string> names;
    if (!all) {
      std::ifstream input(namesPath);
      if (!input) throw std::runtime_error("Cannot open RHS name list");
      for (std::string name; std::getline(input, name);) names.insert(std::move(name));
      if (input.bad()) throw std::runtime_error("Cannot read RHS name list");
    }
    const auto nodes = liveNodes(graph);
    std::unordered_set<const Node*> selected;
    if (!all) for (const auto* node : nodes) {
      if (!names.count(rhsName(node))) continue;
      selected.insert(node);
      if (const auto* reference = rhsReference(rhsRoot(node)); reference && !rhsName(reference->nodePtr).empty())
        selected.insert(reference->nodePtr);
    }

    std::ofstream out(directory / "rhs-root-signatures.tsv");
    if (!out) throw std::runtime_error("Cannot open RHS signature table");
    out << "#meta\t{" << namespaceJson("rhs-root-signature.v2")
        << ",\"stage\":" << jsonString(stage) << ",\"table\":\"rhs-root-signatures\",\"scope\":"
        << jsonString(all ? "all" : "selected-plus-direct-sources")
        << ",\"snapshot_id\":" << jsonString(sessionId + "-snapshot") << "}\n"
        << "name\tnode_id\texists\troot_op\troot_class\twidth\tsigned\tshape\tnamed_source\tconstant_indices"
           "\tpredecessor_count\tassignment_count\tconstant\n";
    const bool beforeWidthInference = stage == "Init" || stage == "SplitArray";
    size_t count = 0;
    for (const auto* node : nodes) {
      if (!all && !selected.count(node)) continue;
      const auto name = rhsName(node);
      const auto* root = rhsRoot(node);
      const auto* reference = rhsReference(root);
      const auto source = rhsName(reference ? reference->nodePtr : nullptr);
      out << (name.empty() ? "\\N" : tsv(name)) << '\t' << node->id << "\ttrue\t";
      if (!root) out << "\\N";
      else {
        out << nativeExpressionOpName(root->opType);
        if (root->nodePtr) out << ":nodePtr";
      }
      out << '\t' << rhsClass(root);
      if (beforeWidthInference) out << "\t\\U\t\\U";
      else if (node->width < 0) out << "\t\\N\t\\N";
      else out << '\t' << node->width << '\t' << (node->sign ? "true" : "false");
      out << '\t' << integers(node->dimension) << '\t'
          << (source.empty() ? "\\N" : tsv(source)) << '\t';
      writeRhsIndices(out, reference ? reference : root);
      out << '\t' << node->prev.size() << '\t' << node->assignTree.size() << '\t'
          << (root && root->opType == OP_INT ? "true" : "false") << '\n';
      ++count;
    }
    out << "#footer\t{\"complete\":true,\"rowCount\":" << count << "}\n";
    out.close();
    checkFile(out);
  }

  void finishSnapshot(const std::string& stage) {
    if (finished || mode != "snapshot") throw std::logic_error("Invalid SemanticNode snapshot lifecycle");
    if (!globalConfig.SemanticNodeExchangeRhs.empty()) {
      writeRhsSignatures(stage, globalConfig.SemanticNodeExchangeRhs);
      finished = true;
      return;
    }
    const auto actual = SemanticNodeSnapshot::capture(graph);
    assignConnectionIds(actual);
    const auto snapshotId = sessionId + "-snapshot";
    writeSnapshot(actual, "", stage, snapshotId);
    const auto metadata = snapshotMetadata(stage, snapshotId);
    writeDirectedEdges(actual, metadata);
    writeSynchronousResetReads(actual, metadata);
    const auto& selection = globalConfig.SemanticNodeExchangeStage;
    if (selection == "F33" || selection == "F34" || selection == "F34R0" || selection == "F34Alias") {
      // ConstantAnalysis removes constants from execution membership while
      // retaining their source catalog entries. Export the distinction without
      // changing the established public inventory or F32 snapshots.
      std::unordered_set<Node*> execution, storage, external, inputs, outputs;
      for (SuperNode* super : graph.sortedSuper)
        for (Node* node : super->member) execution.insert(node);
      storage.insert(graph.memory.begin(), graph.memory.end());
      external.insert(graph.external.begin(), graph.external.end());
      inputs.insert(graph.input.begin(), graph.input.end());
      outputs.insert(graph.output.begin(), graph.output.end());
      std::ofstream membership(directory / "execution-membership.tsv");
      if (!membership) throw std::runtime_error("Cannot open execution membership");
      membership << "#meta\t{" << namespaceJson() << ",\"snapshot_id\":"
                 << jsonString(sessionId + "-snapshot") << ",\"stage\":" << jsonString(stage)
                 << ",\"table\":\"execution-membership\",\"detail_schema\":\"gsim.f33.membership.v1\"}\n"
                 << "node_id\tclassification\tnative_status\texecution_member\tstorage\texternal\tinput\toutput\n";
      size_t count = 0, active = 0, constants = 0, catalog = 0;
      for (Node* node : liveNodes(graph)) {
        const bool executing = execution.count(node) || storage.count(node) || external.count(node);
        const char* classification;
        if (executing) { classification = "active_computation"; ++active; }
        else if (node->status == CONSTANT_NODE) { classification = "inline_constant_source"; ++constants; }
        else { classification = "source_catalog"; ++catalog; }
        membership << node->id << '\t' << classification << '\t' << static_cast<int>(node->status)
                   << '\t' << execution.count(node) << '\t' << storage.count(node)
                   << '\t' << external.count(node) << '\t' << inputs.count(node)
                   << '\t' << outputs.count(node) << '\n';
        ++count;
      }
      membership << "#footer\t{\"complete\":true,\"rowCount\":" << count
                 << ",\"activeComputation\":" << active << ",\"inlineConstantSource\":" << constants
                 << ",\"sourceCatalog\":" << catalog << "}\n";
      membership.close();
      checkFile(membership);
      if (count != actual.nodes.size()) throw std::logic_error("Execution membership inventory mismatch");
    }
    finished = true;
  }
};

SemanticNodeExchange::SemanticNodeExchange(graph& graph, const std::string& directory,
    const std::string& mode, const std::string& inputSha256, const SemanticNodeExchangePass& pass) :
    impl(std::make_unique<Impl>(graph, directory, mode, inputSha256, pass)) {}
SemanticNodeExchange::~SemanticNodeExchange() = default;
void SemanticNodeExchange::touch(Node* node, const char* reason) { impl->touch(node, reason); }
bool SemanticNodeExchange::hasBeforeNode(const Node* node) const { return impl->before.nodes.count(node->id); }
void SemanticNodeExchange::split(Node* parent, const std::vector<Node*>& members, const char* reason) {
  impl->split(parent, members, reason);
}
void SemanticNodeExchange::bitSlice(Node* parent, Node* member, int low, int width) {
  impl->bitSlice(parent, member, low, width);
}
void SemanticNodeExchange::merge(Node* node, Node* representative, const char* reason) {
  impl->merge(node, representative, reason);
}
void SemanticNodeExchange::retire(Node* node, const char* reason) { impl->retire(node, reason); }
void SemanticNodeExchange::nodeProperty(Node* node, const char* reason, int before, int after) {
  impl->nodeProperty(node, reason, before, after);
}
void SemanticNodeExchange::lowerConstant(Node* node, const char* reason, const char* literal) {
  impl->lowerConstant(node, reason, literal);
}
void SemanticNodeExchange::foldExpression(Node* owner, const char* reason, const ENode* expression,
                                         int replacementOp, const char* literal) {
  impl->foldExpression(owner, reason, expression, replacementOp, literal);
}
void SemanticNodeExchange::rewrite(Node* owner, const char* reason, const ENode* before, const ENode* after,
                                  const ENode* parent, int slot) {
  impl->rewrite(owner, reason, before, after, parent, slot);
}
void SemanticNodeExchange::redirect(Node* owner, const char* reason, Node* before, Node* after,
                                   const ENode* expression) {
  impl->redirect(owner, reason, before, after, expression);
}
void SemanticNodeExchange::erase(Node* node, const char* reason) { impl->erase(node, reason); }
void SemanticNodeExchange::retain(Node* node, const char* reason, Node* dependency) {
  impl->retain(node, reason, dependency);
}
void SemanticNodeExchange::commitPass() { impl->commitPass(); }
void SemanticNodeExchange::finishPass() { impl->finishPass(); }
void SemanticNodeExchange::finishPreparation() { impl->finishPreparation(); }
void SemanticNodeExchange::commitSplitArray() { commitPass(); }
void SemanticNodeExchange::finishSplitArray() { finishPass(); }
void SemanticNodeExchange::finishSnapshot(const std::string& stage) { impl->finishSnapshot(stage); }
