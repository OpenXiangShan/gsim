#ifndef SEMANTIC_NODE_EXCHANGE_H
#define SEMANTIC_NODE_EXCHANGE_H

#include <memory>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <vector>

class graph;
class Node;

struct SemanticNodeDefinition {
  int id;
  std::vector<std::string> path;
  std::string name;
  bool operator==(const SemanticNodeDefinition& other) const {
    return id == other.id && path == other.path && name == other.name;
  }
};

struct SemanticConnectionDefinition {
  int source = -1;
  int target = -1;
  std::string kind;
  std::string resolution = "resolved";
  std::vector<int> candidates;
  std::string reason;
  bool operator<(const SemanticConnectionDefinition& other) const {
    return std::tie(source, target, kind, resolution, candidates, reason) <
           std::tie(other.source, other.target, other.kind, other.resolution, other.candidates, other.reason);
  }
  bool operator==(const SemanticConnectionDefinition& other) const {
    return !(*this < other) && !(other < *this);
  }
};

struct SemanticConnectionCoverage {
  bool complete = true;
  size_t resolved = 0;
  size_t unresolved = 0;
};

struct SemanticNodeSnapshot {
  std::map<int, SemanticNodeDefinition> nodes;
  std::set<SemanticConnectionDefinition> connections;
  std::map<std::string, SemanticConnectionCoverage> coverage;
  static SemanticNodeSnapshot capture(graph& graph);
};

struct SemanticNodeExchangePass {
  std::string name = "splitArray";
  std::string instance = "SplitArray#0";
  std::string beforeStage = "Init";
  std::string afterStage = "SplitArray";
  bool deleteOnly = false;
};

// Public named-boundary exchange. No ENode or scheduling graph is serialized.
class SemanticNodeExchange {
 public:
  SemanticNodeExchange(graph& graph, const std::string& directory,
                       const std::string& mode, const std::string& inputSha256 = "",
                       const SemanticNodeExchangePass& pass = {});
  ~SemanticNodeExchange();
  SemanticNodeExchange(const SemanticNodeExchange&) = delete;
  SemanticNodeExchange& operator=(const SemanticNodeExchange&) = delete;

  void touch(Node* node, const char* reason);
  void split(Node* parent, const std::vector<Node*>& members, const char* reason);
  void erase(Node* node, const char* reason);
  void retain(Node* node, const char* reason, Node* dependency = nullptr);
  void commitPass();
  void finishPass();
  // Static preparation bridge, deliberately not an evolution transaction.
  void finishPreparation();
  // Commit executes inside the pass; export runs after the pass returns.
  void commitSplitArray();
  void finishSplitArray();
  void finishSnapshot(const std::string& stage);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl;
};

#endif
