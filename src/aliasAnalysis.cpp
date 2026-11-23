/*
 determine whether two nodes refer to the same value, keep only one copy of it
*/

#include "common.h"
#include "NodeEvolution.h"
#include "SemanticNodeExchange.h"
#include <stack>
#include <map>
#include <memory>
#include <sstream>

/* TODO: array alias */
/* TODO: A = B[idx] */
ENode* Node::isAlias() {
  if (type != NODE_OTHERS) return nullptr;
  if (isArray()) {
    /* alias array A to array B iff
      A <= B (if idx = dim[0], A.arrayval[idx] = B, otherwise A.arrayval[idx] = null ) (Done)
      A[i] <= B[i] for every i  (WIP)
    */
    if (prev.size() == 1 && assignTree.size() == 1 && assignTree[0]->getlval()->getChildNum() == 0 && assignTree[0]->getRoot()->getNode()
        && assignTree[0]->getRoot()->getNode()->type == NODE_OTHERS) {
      return assignTree[0]->getRoot();
    }
    return nullptr;
  }
  if (assignTree.size() != 1) return nullptr;
  if (!assignTree[0]->getRoot()->getNode()) return nullptr;
  if (prev.size() != 1) return nullptr;
  return assignTree[0]->getRoot();
}

ENode* ENode::mergeSubTree(ENode* newSubTree) {
  ENode* ret = newSubTree->dup();
  for (ENode* childENode : child) ret->addChild(childENode->dup());
  return ret;
}

static std::string expressionJson(const ENode* root) {
  std::ostringstream out;
  out << '[';
  std::vector<const ENode*> pending{root};
  bool first = true;
  while (!pending.empty()) {
    const ENode* node = pending.back();
    pending.pop_back();
    if (!first) out << ',';
    first = false;
    if (!node) { out << "null"; continue; }
    out << "{\"op\":" << static_cast<int>(node->opType) << ",\"node\":";
    if (node->nodePtr) out << node->nodePtr->id; else out << "null";
    out << ",\"width\":" << node->width << ",\"sign\":" << (node->sign ? "true" : "false")
        << ",\"values\":[";
    for (size_t i = 0; i < node->values.size(); ++i) {
      if (i) out << ',';
      out << node->values[i];
    }
    out << "],\"text\":\"";
    for (const unsigned char ch : node->strVal) {
      if (ch == '"' || ch == '\\') out << '\\';
      if (ch >= 0x20) out << static_cast<char>(ch);
    }
    out << "\",\"children\":" << node->child.size() << '}';
    pending.insert(pending.end(), node->child.rbegin(), node->child.rend());
  }
  out << ']';
  return out.str();
}

static std::vector<Node*> liveNodesForEvolution(graph* g) {
  std::map<int, Node*> nodes;
  const auto add = [&](Node* node) {
    if (node && node->status != DEAD_NODE && node->status != SPLITTED_NODE) nodes.emplace(node->id, node);
  };
  for (Node* node : g->allNodes) add(node);
  for (Node* node : g->memory) add(node);
  for (Node* node : g->external) add(node);
  for (const auto& entry : g->splitArraySources())
    for (Node* node : entry.second) add(node);
  for (const auto& slice : g->bitSliceSources) add(slice.member);
  std::vector<Node*> result;
  result.reserve(nodes.size());
  for (const auto& entry : nodes) result.push_back(entry.second);
  return result;
}

bool ExpTree::replace(const std::map<Node*, ENode*>& aliasMap, SemanticNodeExchange* trace, Node* owner) {
  std::stack<ENode*> s;
  bool changed = false;
  if (const auto alias = aliasMap.find(getRoot()->getNode()); alias != aliasMap.end()) {
    ENode* previous = getRoot();
    int width = previous->width;
    setRoot(previous->mergeSubTree(alias->second));
    getRoot()->width = width;
    if (trace) trace->rewrite(owner, "identity_alias_operand", previous, getRoot());
    changed = true;
  }
  s.push(getRoot());

  if (getlval()) s.push(getlval());

  while (!s.empty()) {
    ENode* top = s.top();
    s.pop();
    for (size_t i = 0; i < top->getChildNum(); i ++) {
      if (!top->getChild(i)) continue;
      s.push(top->getChild(i));
      Node* replaceNode = top->getChild(i)->getNode();
      if (!replaceNode) continue;
      if (const auto alias = aliasMap.find(replaceNode); alias != aliasMap.end()) {
        ENode* newChild = top->getChild(i)->mergeSubTree(alias->second);
        newChild->width = top->getChild(i)->width;
        if (trace) trace->rewrite(owner, "identity_alias_operand", top->getChild(i), newChild, top, i);
        top->setChild(i, newChild);
        changed = true;
      }
    }
  }
  return changed;
}
/*
A -> |         | -> E
     | C  -> D |
B -> |         | -> F
           remove   
*/
void graph::aliasAnalysis() {
  auto* exchange = semanticNodeExchange;
  /* counters */
  size_t totalNodes = 0;
  size_t aliasNum = 0;
  size_t totalSuper = sortedSuper.size();
  std::map<Node*, ENode*> aliasMap;
  std::unique_ptr<NodeEvolutionTrace> trace;
  if (!globalConfig.AliasAnalysisTracePath.empty()) {
    trace = std::make_unique<NodeEvolutionTrace>(globalConfig.AliasAnalysisTracePath, name, "AliasAnalysis",
                                                 globalConfig.NodeEvolutionInputSha256);
    const auto nodes = liveNodesForEvolution(this);
    trace->inventory("before", nodes);
  }
  for (SuperNode* super : sortedSuper) {
    totalNodes += super->member.size();
    for (Node* member : super->member) {
      if (member->status != VALID_NODE) continue;
      ENode* enode = member->isAlias(); // may be a[0]
      if (!enode) continue;
      aliasNum ++;
      Node* aliasNode = enode->getNode();
      ENode* aliasENode = enode;
      if (aliasMap.find(aliasNode) != aliasMap.end()) {
        aliasENode = enode->mergeSubTree(aliasMap[aliasNode]);
      }
      if (trace) {
        trace->migration(member, aliasNode, "identity-alias", expressionJson(aliasENode));
        trace->event("delete", "identity-alias", {member}, {});
      }
      if (exchange) {
        exchange->merge(member, aliasENode->getNode(), "identity_alias");
        exchange->retire(member, "identity_alias");
      }
      member->status = DEAD_NODE;
      aliasMap[member] = aliasENode;
    }
  }
  /* update assignTree */
  for (SuperNode* super : sortedSuper) {
    for (Node* member : super->member) {
      if (member->status == DEAD_NODE) continue;
      if (exchange && member->clock && aliasMap.find(member->clock) != aliasMap.end())
        exchange->orphanedClock(member, member->clock);
      bool changed = false;
      for (ExpTree* tree : member->assignTree) changed |= tree->replace(aliasMap, exchange, member);
      if (member->resetTree) changed |= member->resetTree->replace(aliasMap, exchange, member);
      if (trace && changed) trace->event("rewrite", "alias-expression-substitution", {member}, {member});
    }
  }

  removeNodesNoConnect(DEAD_NODE);
  reconnectAll();
  if (exchange) exchange->commitPass();
  if (trace) {
    trace->inventory("after", liveNodesForEvolution(this));
    trace->finish();
  }
  printf("[aliasAnalysis] remove %ld alias (%ld -> %ld)\n", aliasNum, totalNodes, totalNodes - aliasNum);
  printf("[aliasAnalysis] remove %ld superNodes (%ld -> %ld)\n", totalSuper - sortedSuper.size(), totalSuper, sortedSuper.size());

}
