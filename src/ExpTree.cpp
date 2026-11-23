#include <stack>
#include <utility>
#include "common.h"
#include "SemanticNodeExchange.h"

void ExpTree::when2mux(int width) {
  if (getRoot()->opType != OP_WHEN || width >= BASIC_WIDTH) return;
  std::stack<ENode*>s;
  s.push(getRoot());
  std::set<ENode*> whenNodes;
  bool update = true;
  while (!s.empty()) {
    ENode* top = s.top();
    s.pop();
    if (top->opType != OP_WHEN) continue;
    /* TODO: optimize invalid */
    if (top->getChild(1) && (top->getChild(1)->opType != OP_WHEN && top->getChild(1)->opType != OP_INVALID)
      && top->getChild(2) && (top->getChild(2)->opType != OP_WHEN && top->getChild(2)->opType != OP_INVALID)) {
      whenNodes.insert(top);
      for (ENode* child : top->child) s.push(child);
    } else {
      update = false;
      break;
    }
  }
  if (update) {
    for (ENode* when : whenNodes) when->opType = OP_MUX;
  }
}

/* add OP_CAT or OP_BITS to match expWidth with nodeWidth */
void ExpTree::matchWidth(int width, SemanticNodeExchange* trace, Node* owner) {
  const auto replace = [&](ENode* parent, int slot, ENode* previous, ENode* current) {
    if (trace) trace->rewrite(owner, "match_assignment_width", previous, current, parent, slot);
    if (parent) parent->setChild(slot, current);
    else setRoot(current);
  };
  std::vector<std::pair<ENode*, int>> allNodes;
  std::stack<ENode*>s;
  /* generate all nodes that need to be updated, passing down to when children */
  if (getRoot()->opType != OP_WHEN && getRoot()->opType != OP_RESET) {
    allNodes.push_back(std::make_pair(nullptr, -1));
  } else {
    s.push(getRoot());
    getRoot()->width = width;
  }
  while (!s.empty()) {
    ENode* top = s.top();
    s.pop();
    for (size_t i = 1; i < top->getChildNum(); i ++) {
      ENode* child = top->getChild(i);
      if (child) {
        if (child->opType == OP_WHEN || child->opType == OP_RESET) {
          s.push(child);
          child->width = width;
        }
        else allNodes.push_back(std::make_pair(top, i));
      }
    }
  }
  /* update node width */
  for (auto iter : allNodes) {
    ENode* oldNode = iter.first ? iter.first->getChild(iter.second) : getRoot();
    if (width > oldNode->width) { // add OP_CAT
      if (oldNode->opType == OP_INT || oldNode->opType == OP_INVALID) {
        oldNode->width = width;
      } else if (oldNode->sign) {
          ENode* sext = new ENode(OP_SEXT);
          sext->width = width;
          sext->sign = true;
          sext->addVal(width);
          sext->addChild(oldNode);
          replace(iter.first, iter.second, oldNode, sext);
      } else {
        ENode* pad = new ENode(OP_PAD);
        pad->addVal(width);
        pad->width = width;
        pad->addChild(oldNode);
        replace(iter.first, iter.second, oldNode, pad);
      }
    } else if (width < oldNode->width) {
      if (oldNode->opType == OP_INVALID) {
        oldNode->width = width;
      } else {
        ENode* bits = new ENode(OP_BITS);
        bits->width = width;
        bits->sign = oldNode->sign;
        bits->addVal(width - 1);
        bits->addVal(0);
        bits->addChild(oldNode);
        replace(iter.first, iter.second, oldNode, bits);
      }
    }
  }
}

ENode* allocIntEnode(int width, std::string val, bool sign) {
  ENode* ret = new ENode(OP_INT);
  ret->width = width;
  ret->strVal = val;
  // If the caller knows this literal is signed, keep the tag; otherwise
  // infer sign from a leading '-'.
  ret->sign = sign || (!val.empty() && val[0] == '-');
  return ret;
}

ExpTree* ExpTree::dup() {
  ExpTree* ret = new ExpTree(getRoot()->dup(), getlval()->dup());
  return ret;
}
