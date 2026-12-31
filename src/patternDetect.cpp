#include <cstdio>
#include <string>
#include "common.h"
/* detect and optimize some specific patterns */
/* behind constantAnalysis */
/* pattern 1:
  oneHot = dshl(1, shift)
  _T_0 = bits(oneHot, 0, 0)
  _T_1 = bits(oneHot, 1, 1)
  ....
  optimize:
  _T_i = shift == i
*/
static ENode* isDshlOne(ENode* enode) {
  if(enode->opType != OP_DSHL || enode->getChild(0)->opType != OP_INT) return nullptr;
  auto value = firStrBase(enode->getChild(0)->strVal);
  if (value.second != "1") return nullptr;
  if (enode->getChild(1)->nodePtr) return enode->getChild(1);
  return nullptr;
}
static bool isBitsOne(ENode* enode) {
  return (enode->opType == OP_BITS && enode->values[0] == enode->values[1]);
}
bool checkPattern1(Node* node) {
  if (node->isArray() || node->type != NODE_OTHERS || node->assignTree.size() != 1) return false;
  ENode* root = node->assignTree[0]->getRoot();
  ENode* shiftENode = isDshlOne(root);
  if (!shiftENode) return false;
  bool ret = true;
  for (Node* next : node->next) {
    if (next->isArray() || next->assignTree.size() != 1 || !isBitsOne(next->assignTree[0]->getRoot())) {
      ret = false;
      continue;
    }
    ENode* intENode = allocIntEnode(shiftENode->width, std::to_string(next->assignTree[0]->getRoot()->values[0]));
    ENode* eq = new ENode(OP_EQ);
    eq->width = 1;
    eq->addChild(shiftENode->dup());
    eq->addChild(intENode);
    ExpTree* newTree = new ExpTree(eq, new ENode(next));
    next->assignTree.clear();
    next->assignTree.push_back(newTree);
  }
  if (ret) node->status = DEAD_NODE;
  return ret;
}

// rop = op[high_bit:low_bit]
static void BITS_mpz(mpz_t rop, const mpz_t op, size_t high_bit, size_t low_bit) {
  mpz_fdiv_q_2exp(rop, op, low_bit);
  mpz_fdiv_r_2exp(rop, rop, high_bit - low_bit + 1);
}

/* Compare each field of a concatenation with its slice of the constant. */
bool checkPattern2(Node* node) {
  if (node->isArray() || node->type != NODE_OTHERS || node->assignTree.size() != 1) return false;
  ENode* equalNode = node->assignTree[0]->getRoot();
  if (equalNode->opType != OP_EQ || equalNode->getChild(1)->opType != OP_INT) return false;

  ENode* value = equalNode->getChild(0);
  std::vector<ENode*> fields;
  if (value->opType == OP_CAT) {
    fields = value->child;
  } else if (value->opType == OP_OR) {
    ENode* shl = value->getChild(0);
    ENode* low = value->getChild(1);
    if (shl->opType != OP_SHL) return false;
    if (low->opType == OP_PAD) low = low->getChild(0);
    // Only a shift and an adjacent, non-overlapping low field form a cat.
    if (shl->values[0] != low->width || shl->sign || low->sign) return false;
    fields = {shl->getChild(0), low};
  } else {
    return false;
  }

  auto [base, digits] = firStrBase(equalNode->getChild(1)->strVal);
  mpz_t constant, slice;
  mpz_init_set_str(constant, digits.c_str(), base);
  mpz_init(slice);
  int high = value->width;
  for (ENode*& field : fields) {
    BITS_mpz(slice, constant, high - 1, high - field->width);
    high -= field->width;
    ENode* eq = new ENode(OP_EQ);
    eq->width = 1;
    eq->addChild(field->dup());
    eq->addChild(allocIntEnode(field->width, mpzToString(slice, 10)));
    field = eq;
  }
  mpz_clears(constant, slice, nullptr);

  auto combine = [&](auto&& self, size_t begin, size_t end) -> ENode* {
    if (end - begin == 1) return fields[begin];
    size_t mid = (begin + end) / 2;
    ENode* both = new ENode(OP_AND);
    both->width = 1;
    both->addChild(self(self, begin, mid));
    both->addChild(self(self, mid, end));
    return both;
  };
  node->assignTree[0]->setRoot(combine(combine, 0, fields.size()));
  return true;
}

void graph::patternDetect() {
  int num1 = 0;
  int num2 = 0;
  for (SuperNode* super : sortedSuper) {
    for (Node* member : super->member) {
      num2 += checkPattern2(member);
      num1 += checkPattern1(member);
    }
  }
  removeNodesNoConnect(DEAD_NODE);
  reconnectAll();
  printf("[patternDetect] find %d pattern1\n", num1);
  printf("[patternDetect] find %d pattern2\n", num2);
}
