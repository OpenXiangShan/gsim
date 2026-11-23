#include "common.h"
#include "SemanticNodeExchange.h"
#include <stack>
#include <tuple>
#include <unordered_set>

void fillEmptyWhen(ExpTree* newTree, ENode* oldNode);

void Node::invalidArrayOptimize() {
  if (!isArray()) return;
  if (type != NODE_OTHERS) return;
  /* can compute in AST2Graph and pass using member variable */
  std::set<int> allIdx;
  int beg, end;
  for (ExpTree* tree : assignTree) {
    std::tie(beg, end) = tree->getlval()->getIdx(this);
    if (beg < 0) return;  // varialble index
    for (int i = beg; i <= end; i ++) {
      if (allIdx.find(i) != allIdx.end()) return; // multiple assignment
      allIdx.insert(i);
    }
  }
  for (ExpTree* tree : assignTree) fillEmptyWhen(tree, new ENode(OP_INVALID));
}

bool subTreeEq(ENode* enode1, ENode* enode2) {
  using Pair = std::pair<ENode*, ENode*>;
  struct Hash {
    size_t operator()(const Pair& pair) const {
      const size_t left = std::hash<ENode*>{}(pair.first);
      const size_t right = std::hash<ENode*>{}(pair.second);
      return left ^ (right + 0x9e3779b9u + (left << 6) + (left >> 2));
    }
  };
  std::vector<Pair> pending{{enode1, enode2}};
  std::unordered_set<Pair, Hash> visited;
  while (!pending.empty()) {
    const auto [left, right] = pending.back();
    pending.pop_back();
    if (left == right) continue;
    if (!left || !right) return false;
    // ExprOpt precedes alias analysis. Compare the actual native boundary and
    // every functional field, rather than a later pass's representative map.
    if (left->opType != right->opType || left->width != right->width ||
        left->sign != right->sign || left->isClock != right->isClock ||
        left->reset != right->reset || left->nodePtr != right->nodePtr ||
        left->memoryNode != right->memoryNode || left->values != right->values ||
        left->strVal != right->strVal || left->child.size() != right->child.size()) return false;
    if (!visited.emplace(left, right).second) continue;
    for (size_t index = 0; index < left->child.size(); ++index)
      pending.emplace_back(left->child[index], right->child[index]);
  }
  return true;
}

void ExpTree::treeOpt(SemanticNodeExchange* trace, Node* owner) {
  std::stack<std::tuple<ENode*, ENode*, int>> s;
  s.push(std::make_tuple(getRoot(), nullptr, -1));

  while(!s.empty()) {
    ENode* top, *parent;
    int idx;
    std::tie(top, parent, idx) = s.top();
    s.pop();
    if (!top) continue;
    if (top->opType == OP_WHEN || top->opType == OP_MUX) {
      if (top->getChild(1) && subTreeEq(top->getChild(1), top->getChild(2))) {
        if (trace) trace->rewrite(owner, "equal_mux_arms", top, top->getChild(1), parent, idx);
        if (parent) {
          parent->setChild(idx, top->getChild(1));
        } else {
          setRoot(top->getChild(1));
        }
        s.push(std::make_tuple(top->getChild(1), parent, idx));
        continue;
      }
    }
    if (top->opType == OP_ASASYNCRESET) {
      if (trace) trace->rewrite(owner, "remove_as_async_reset", top, top->getChild(0), parent, idx);
      if (parent) {
        parent->setChild(idx, top->getChild(0));
      } else {
        setRoot(top->getChild(0));
      }
      s.push(std::make_tuple(top->getChild(0), parent, idx));
      continue;
    }
    if (top->opType == OP_ASSINT || top->opType == OP_ASUINT) {
      if (top->getChild(0)->sign == top->sign && top->getChild(0)->width == top->width) {
        if (trace) trace->rewrite(owner, "remove_redundant_cast", top, top->getChild(0), parent, idx);
        if (parent) {
          parent->setChild(idx, top->getChild(0));
        } else {
          setRoot(top->getChild(0));
        }
        s.push(std::make_tuple(top->getChild(0), parent, idx));
        continue;
      }
    }
    /* width = 1 xor 0*/
    for (size_t i = 0; i < top->child.size(); i ++) {
      if (top->child[i]) s.push(std::make_tuple(top->child[i], top, i));
    }
  }
}

void graph::exprOpt() {
  auto* trace = semanticNodeExchange;
  for (SuperNode* super : sortedSuper) {
    if (super->superType != SUPER_VALID) continue;
    for (Node* node : super->member) {
      if (node->width == 0) {
        if (trace) trace->lowerConstant(node, "zero_width_constant", "0");
        node->assignTree.clear();
        ENode* enodeInt = allocIntEnode(0, "0");
        node->assignTree.push_back(new ExpTree(enodeInt, node));
        continue;
      }
      for (ExpTree* tree : node->assignTree) tree->treeOpt(trace, node);
      if (node->resetTree) node->resetTree->treeOpt(trace, node);
    }
  }

  reconnectAll();
  if (trace) trace->commitPass();
}
