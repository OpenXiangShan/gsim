#include "common.h"

#include <iostream>

Config::Config() {}
Config globalConfig;

bool subTreeEq(ENode* left, ENode* right);

namespace {

ENode* expression(OPType kind, int width, std::vector<ENode*> children = {}) {
  ENode* result = new ENode(kind);
  result->width = width;
  result->child = std::move(children);
  return result;
}

void equality() {
  Assert(subTreeEq(nullptr, nullptr), "two absent branches are equal");
  ENode* one = allocIntEnode(1, "1");
  Assert(!subTreeEq(nullptr, one) && !subTreeEq(one, nullptr), "absent and present branches differ");
  Node memoryA(NODE_MEMORY), memoryB(NODE_MEMORY);
  ENode* address = allocIntEnode(2, "1");
  ENode* readA = expression(OP_READ_MEM, 8, {address});
  ENode* readB = expression(OP_READ_MEM, 8, {address});
  readA->memoryNode = &memoryA;
  readB->memoryNode = &memoryB;
  Assert(!subTreeEq(readA, readB), "reads from different memories were conflated");
  readB->memoryNode = &memoryA;
  Assert(subTreeEq(readA, readB), "identical memory reads differ");
  readB->isClock = true;
  Assert(!subTreeEq(readA, readB), "clock type was ignored");
  readB->isClock = false;
  readB->reset = ASYRESET;
  Assert(!subTreeEq(readA, readB), "reset type was ignored");
  ENode* callA = expression(OP_EXT_FUNC, 8), *callB = expression(OP_EXT_FUNC, 8);
  callA->strVal = "dpi_a";
  callB->strVal = "dpi_b";
  Assert(!subTreeEq(callA, callB), "non-integer semantic strings were ignored");
  ENode* left = expression(OP_WHEN, 1, {one, one, nullptr});
  ENode* right = expression(OP_WHEN, 1, {one, one, nullptr});
  Assert(subTreeEq(left, right), "identical nested partial branches differ");
}

void traversal() {
  Node source(NODE_INP);
  source.width = 8;
  ENode* reference = new ENode(&source);
  reference->width = 8;
  ENode* mux = expression(OP_MUX, 8, {allocIntEnode(1, "1"), reference, reference});
  ENode* cast = expression(OP_ASSINT, 8, {mux});
  cast->sign = true;
  ExpTree signedTree(cast, &source);
  signedTree.treeOpt();
  Assert(signedTree.getRoot() == cast && cast->getChild(0) == reference,
         "retained signed cast prevented optimizing its subtree");
  ENode* emptyWhen = expression(OP_WHEN, 8, {allocIntEnode(1, "1"), nullptr, nullptr});
  ExpTree emptyTree(emptyWhen, &source);
  emptyTree.treeOpt();
  Assert(emptyTree.getRoot() == emptyWhen, "empty when became an invalid null-root assignment");
  ENode* first = expression(OP_WHEN, 8, {allocIntEnode(1, "1"), reference, nullptr});
  ENode* second = expression(OP_WHEN, 8, {allocIntEnode(1, "1"), reference, nullptr});
  ENode* outer = expression(OP_MUX, 8, {allocIntEnode(1, "0"), first, second});
  ExpTree nestedTree(outer, &source);
  nestedTree.treeOpt();
  Assert(nestedTree.getRoot() == first, "equal nested partial branches were not optimized");
}

void deepDag() {
  ENode* left = allocIntEnode(1, "1"), *right = allocIntEnode(1, "1");
  for (int depth = 0; depth != 50000; ++depth) {
    left = expression(OP_NOT, 1, {left});
    right = expression(OP_NOT, 1, {right});
  }
  Assert(subTreeEq(left, right), "deep equivalent expressions differ");
  ENode* sharedLeft = allocIntEnode(1, "0"), *sharedRight = allocIntEnode(1, "0");
  for (int depth = 0; depth != 40; ++depth) {
    sharedLeft = expression(OP_XOR, 1, {sharedLeft, sharedLeft});
    sharedRight = expression(OP_XOR, 1, {sharedRight, sharedRight});
  }
  Assert(subTreeEq(sharedLeft, sharedRight), "shared DAG equality is not memoized");
}

} // namespace

int main() {
  equality();
  traversal();
  deepDag();
  std::cout << "F32 ExprOpt null, full identity, retained-cast and deep-DAG regression passed\n";
  return 0;
}
