/*
  Generator instructions for every nodes in sortedSuperNodes
  merge constantNode into here
*/

#include <cstdio>
#include <map>
#include <gmp.h>
#include <queue>
#include <stack>
#include <tuple>
#include <utility>
#include <fstream>

#include "common.h"
#include "SemanticNodeExchange.h"
#include "graph.h"
#include "opFuncs.h"

#define Child(id, name) getChild(id)->name
#define ChildCons(id, name) consEMap[getChild(id)]->name

void fillEmptyWhen(ExpTree* newTree, ENode* oldNode);
static void recomputeAllNodes();
bool allOnes(mpz_t& val, int width);

static std::map<Node*, valInfo*> consMap;
static std::map<ENode*, valInfo*> consEMap;

static int possibleOneWidth(ENode* node) {
  const valInfo* info = consEMap.at(node);
  if (info->status == VAL_CONSTANT && mpz_sgn(info->consVal) >= 0) {
    if (mpz_sgn(info->consVal) == 0) return 0;
    return std::min(static_cast<size_t>(node->width), mpz_sizeinbase(info->consVal, 2));
  }
  if (node->sign || info->sign || info->possibleOneWidth < 0) return node->width;
  return std::min(node->width, info->possibleOneWidth);
}

static void propagateZeroHighBits(valInfo* result, int bound) {
  if (result->sign || bound >= result->width) return;
  result->possibleOneWidth = std::max(0, bound);
  if (bound <= 0) result->setConstantByStr("0");
}

struct computeOrder {
  bool operator()(Node* n1, Node* n2) {
    if (n2->type == NODE_REG_SRC) return false;
    if (n1->type == NODE_REG_SRC) return true;
    return n1->order > n2->order;
  }
};

static std::priority_queue<Node*, std::vector<Node*>, computeOrder> recomputeQueue;
static std::set<Node*> uniqueRecompute;

static std::string jsonEscape(const std::string& in) {
  std::string out;
  out.reserve(in.size() + 8);
  for (unsigned char c : in) {
    switch (c) {
      case '\"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\b': out += "\\b"; break;
      case '\f': out += "\\f"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20) {
          char buf[7];
          snprintf(buf, sizeof(buf), "\\u%04x", c);
          out += buf;
        } else {
          out += c;
        }
    }
  }
  return out;
}

static void addRecompute(Node* node) {
  if (uniqueRecompute.find(node) == uniqueRecompute.end()) {
    recomputeQueue.push(node);
    uniqueRecompute.insert(node);
  }
}

static bool mpzOutOfBound(mpz_t& val, int width) {
  mpz_t tmp;
  mpz_init(tmp);
  mpz_set_ui(tmp, 1);
  mpz_mul_2exp(tmp, tmp, width);
  mpz_sub_ui(tmp, tmp, 1);
  if (mpz_cmp(val, tmp) > 0) return true;
  return false;
}

valInfo* setENodeCons(ENode* enode, std::string str) {
  valInfo* consInfo = new valInfo(enode->width, enode->sign);
  consInfo->setConstantByStr(str);
  consEMap[enode] = consInfo;
  return consInfo;
}

valInfo* setNodeCons(Node* node, std::string str) {
  node->status = CONSTANT_NODE;
  valInfo* consInfo = new valInfo(node->width, node->sign);
  consInfo->setConstantByStr(str);
  consMap[node] = consInfo;
  return consInfo;
}

bool cons_resetConsEq(valInfo* dstInfo, valInfo* resetInfo) {
  if (!resetInfo) return true;
  if (resetInfo->status == VAL_EMPTY) return true;
  mpz_t consVal;
  mpz_init(consVal);
  mpz_set(consVal, dstInfo->status == VAL_CONSTANT ? dstInfo->consVal : dstInfo->assignmentCons);
  if (resetInfo->status == VAL_CONSTANT && mpz_cmp(resetInfo->consVal, consVal) == 0) return true;
  if (resetInfo->sameConstant && mpz_cmp(resetInfo->assignmentCons, consVal) == 0) return true;
  return false;
}

valInfo* ENode::consMux(bool isLvalue) {
  /* cond is constant */
  if (ChildCons(0, status) == VAL_CONSTANT) {
    if (mpz_cmp_ui(ChildCons(0, consVal), 0) == 0) return consEMap[getChild(2)];
    else return consEMap[getChild(1)];
  }
  if (ChildCons(1, status) == VAL_CONSTANT && ChildCons(2, status) == VAL_CONSTANT) {
    if (mpz_cmp(ChildCons(1, consVal), ChildCons(2, consVal)) == 0) {
      return consEMap[getChild(1)];
    }
  }
  return new valInfo(width, sign);
}

valInfo* ENode::consWhen(Node* node, bool isLvalue) {
  /* cond is constant */
  if (ChildCons(0, status) == VAL_CONSTANT) {
    if (mpz_cmp_ui(ChildCons(0, consVal), 0) == 0) {
      if (getChild(2)) return consEMap[getChild(2)];
      else {
        valInfo* consInfo = new valInfo(0, 0);
        consInfo->status = VAL_EMPTY;
        return consInfo;
      }
    } else {
      if (getChild(1)) return consEMap[getChild(1)];
      valInfo* consInfo = new valInfo(0, 0);
      consInfo->status = VAL_EMPTY;
      return consInfo;
    }
  }
  if (getChild(1) && ChildCons(1, status) == VAL_CONSTANT && getChild(2) && ChildCons(2, status) == VAL_CONSTANT) {
    if (mpz_cmp(ChildCons(1, consVal), ChildCons(2, consVal)) == 0) {
      return consEMap[getChild(1)];
    }
  }
  if (getChild(1) && ChildCons(1, status) == VAL_INVALID && (node->type == NODE_OTHERS)) {
    if (getChild(2)) return consEMap[getChild(2)];
    valInfo* consInfo = new valInfo(0, 0);
    consInfo->status = VAL_EMPTY;
    return consInfo;
  }
  if (getChild(2) && ChildCons(2, status) == VAL_INVALID && (node->type == NODE_OTHERS)) {
    if (getChild(1)) return consEMap[getChild(1)];
    valInfo* consInfo = new valInfo(0, 0);
    consInfo->status = VAL_EMPTY;
    return consInfo;
  }

  valInfo* ret = new valInfo(width, sign);

  if ((!getChild(1) || ChildCons(1, status) == VAL_EMPTY) && (!getChild(2) || ChildCons(2, status) == VAL_EMPTY)) {
    ret->status = VAL_EMPTY;
  } else if ((!getChild(1) || ChildCons(1, status) == VAL_EMPTY) && getChild(2)) {
    if (ChildCons(2, sameConstant)) {
      ret->sameConstant = true;
      mpz_set(ret->assignmentCons, ChildCons(2, assignmentCons));
    }
    if (ChildCons(2, beg) != ChildCons(2, end)) {
      for (int i = ChildCons(2, beg); i <= ChildCons(2, end); i ++) {
        if (ChildCons(2, getMemberInfo(i)) && ChildCons(2, getMemberInfo(i))->status == VAL_CONSTANT) {
          valInfo* info = new valInfo(width, sign);
          info->sameConstant = true;
          mpz_set(info->assignmentCons, ChildCons(2, getMemberInfo(i))->consVal);
          ret->memberInfo.push_back(info);
        } else {
          ret->memberInfo.push_back(nullptr);
        }
      }
    }
  } else if (getChild(1) && (!getChild(2) || ChildCons(2, status) == VAL_EMPTY)) {
    if (ChildCons(1, sameConstant)) {
      ret->sameConstant = true;
      mpz_set(ret->assignmentCons, ChildCons(1, assignmentCons));
    }
  } else if (getChild(1) && getChild(2)) {
    if (ChildCons(1, sameConstant) && ChildCons(2, sameConstant) && (mpz_cmp(ChildCons(1, assignmentCons), ChildCons(2, assignmentCons)) == 0)) {
      ret->sameConstant = true;
      mpz_set(ret->assignmentCons, ChildCons(1, assignmentCons));
    }
  }
  return ret;
}

valInfo* ENode::consGroup(Node* node, bool isLvalue) {
  bool isSameConstant = true;
  bool isStart = true;
  mpz_t sameConsVal;
  mpz_init(sameConsVal);
  for (size_t i = 0; i < getChildNum(); i++) {
    if (ChildCons(i, status) != VAL_CONSTANT) {
      isSameConstant = false;
      break;
    }
    if (isStart) {
      mpz_set(sameConsVal, ChildCons(i, consVal));
      isStart = false;
    }
    if (mpz_cmp(sameConsVal, ChildCons(i, consVal)) != 0) {
      isSameConstant = false;
      break;
    }
  }
  valInfo* ret = new valInfo(width, sign);
  if (isSameConstant) {
    ret->status = VAL_CONSTANT;
    mpz_set(ret->consVal, sameConsVal);
    ret->updateConsVal();
  }
  for (size_t i = 0; i < getChildNum(); i ++) ret->memberInfo.push_back(consEMap[getChild(i)]);
  return ret;
}

valInfo* ENode::consAdd(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  if ((ChildCons(0, status) == VAL_CONSTANT) && (ChildCons(1, status) == VAL_CONSTANT)) {
    us_add(ret->consVal, ChildCons(0, consVal), ChildCons(0, width), ChildCons(1, consVal), ChildCons(1, width));
    ret->updateConsVal();
  }
  return ret;
}

valInfo* ENode::consSub(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  if ((ChildCons(0, status) == VAL_CONSTANT) && (ChildCons(1, status) == VAL_CONSTANT)) {
    us_sub(ret->consVal, ChildCons(0, consVal), ChildCons(1, consVal), width);
    ret->updateConsVal();
  }
  return ret;
}

valInfo* ENode::consMul(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  if ((ChildCons(0, status) == VAL_CONSTANT) && (ChildCons(1, status) == VAL_CONSTANT)) {
    us_mul(ret->consVal, ChildCons(0, consVal), ChildCons(0, width), ChildCons(1, consVal), ChildCons(1, width));
    ret->updateConsVal();
  }
  return ret;
}

valInfo* ENode::consDIv(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  if ((ChildCons(0, status) == VAL_CONSTANT) && (ChildCons(1, status) == VAL_CONSTANT)) {
    us_div(ret->consVal, ChildCons(0, consVal), ChildCons(0, width), ChildCons(1, consVal), ChildCons(1, width));
    ret->updateConsVal();
  }
  return ret;
}

valInfo* ENode::consRem(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  if ((ChildCons(0, status) == VAL_CONSTANT) && (ChildCons(1, status) == VAL_CONSTANT)) {
    us_rem(ret->consVal, ChildCons(0, consVal), ChildCons(0, width), ChildCons(1, consVal), ChildCons(1, width));
    ret->updateConsVal();
  }
  return ret;
}

valInfo* ENode::consLt(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  if ((ChildCons(0, status) == VAL_CONSTANT) && (ChildCons(1, status) == VAL_CONSTANT)) {
    us_lt(ret->consVal, ChildCons(0, consVal), ChildCons(0, width), ChildCons(1, consVal), ChildCons(1, width));
    ret->updateConsVal();
  } else if (!Child(0, sign) && ChildCons(1, status) == VAL_CONSTANT && mpz_sgn(ChildCons(1, consVal)) == 0) {
    ret->setConstantByStr("0");
  }
  return ret;
}

valInfo* ENode::consLeq(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  if ((ChildCons(0, status) == VAL_CONSTANT) && (ChildCons(1, status) == VAL_CONSTANT)) {
    us_leq(ret->consVal, ChildCons(0, consVal), ChildCons(0, width), ChildCons(1, consVal), ChildCons(1, width));
    ret->updateConsVal();
  }
  return ret;
}

valInfo* ENode::consGt(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  if ((ChildCons(0, status) == VAL_CONSTANT) && (ChildCons(1, status) == VAL_CONSTANT)) {
    us_gt(ret->consVal, ChildCons(0, consVal), ChildCons(0, width), ChildCons(1, consVal), ChildCons(1, width));
    ret->updateConsVal();
  }
  return ret;
}

valInfo* ENode::consGeq(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  if ((ChildCons(0, status) == VAL_CONSTANT) && (ChildCons(1, status) == VAL_CONSTANT)) {
    us_geq(ret->consVal, ChildCons(0, consVal), ChildCons(0, width), ChildCons(1, consVal), ChildCons(1, width));
    ret->updateConsVal();
  }
  return ret;
}

valInfo* ENode::consEq(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  if ((ChildCons(0, status) == VAL_CONSTANT) && (ChildCons(1, status) == VAL_CONSTANT)) {
    us_eq(ret->consVal, ChildCons(0, consVal), ChildCons(0, width), ChildCons(1, consVal), ChildCons(1, width));
    ret->updateConsVal();
  } else if ((ChildCons(0, status) == VAL_CONSTANT && mpzOutOfBound(ChildCons(0, consVal), Child(1, width)))
      ||(ChildCons(1, status) == VAL_CONSTANT && mpzOutOfBound(ChildCons(1, consVal), Child(0, width)))) {
    ret->setConstantByStr("0");
  }
  return ret;
}

valInfo* ENode::consNeq(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  if ((ChildCons(0, status) == VAL_CONSTANT) && (ChildCons(1, status) == VAL_CONSTANT)) {
    us_neq(ret->consVal, ChildCons(0, consVal), ChildCons(0, width), ChildCons(1, consVal), ChildCons(1, width));
    ret->updateConsVal();
  }
  return ret;
}

valInfo* ENode::consDshl(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  if ((ChildCons(0, status) == VAL_CONSTANT) && (ChildCons(1, status) == VAL_CONSTANT)) {
    if (sign) TODO();
    u_dshl(ret->consVal, ChildCons(0, consVal), ChildCons(0, width), ChildCons(1, consVal), ChildCons(1, width));
    ret->updateConsVal();
  }
  return ret;
}

valInfo* ENode::consDshr(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  if ((ChildCons(0, status) == VAL_CONSTANT) && (ChildCons(1, status) == VAL_CONSTANT)) {
    (sign ? s_dshr : u_dshr)(ret->consVal, ChildCons(0, consVal), ChildCons(0, width), ChildCons(1, consVal), ChildCons(1, width));
    ret->updateConsVal();
  }
  return ret;
}

valInfo* ENode::consAnd(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  if ((ChildCons(0, status) == VAL_CONSTANT) && (ChildCons(1, status) == VAL_CONSTANT)) {
    if (sign) TODO();
    u_and(ret->consVal, ChildCons(0, consVal), ChildCons(0, width), ChildCons(1, consVal), ChildCons(1, width));
    ret->updateConsVal();
  } else if ((ChildCons(0, status) == VAL_CONSTANT && mpz_sgn(ChildCons(0, consVal)) == 0) ||
            (ChildCons(1, status) == VAL_CONSTANT && mpz_sgn(ChildCons(1, consVal)) == 0)) {
          ret->setConstantByStr("0");
  }
  return ret;
}

valInfo* ENode::consOr(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  mpz_t mask;
  mpz_init(mask);
  mpz_set_ui(mask, 1);
  mpz_mul_2exp(mask, mask, width);
  mpz_sub_ui(mask, mask, 1);
  if ((ChildCons(0, status) == VAL_CONSTANT) && (ChildCons(1, status) == VAL_CONSTANT)) {
    if (sign) TODO();
    u_ior(ret->consVal, ChildCons(0, consVal), ChildCons(0, width), ChildCons(1, consVal), ChildCons(1, width));
    ret->updateConsVal();
  } else if ((ChildCons(0, status) == VAL_CONSTANT && mpz_cmp(ChildCons(0, consVal), mask) == 0) ||
            (ChildCons(1, status) == VAL_CONSTANT && mpz_cmp(ChildCons(1, consVal), mask) == 0)) {
    mpz_set(ret->consVal, mask);
    ret->updateConsVal();
  }
  return ret;
}

valInfo* ENode::consXor(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  if ((ChildCons(0, status) == VAL_CONSTANT) && (ChildCons(1, status) == VAL_CONSTANT)) {
    if (sign) TODO();
    u_xor(ret->consVal, ChildCons(0, consVal), ChildCons(0, width), ChildCons(1, consVal), ChildCons(1, width));
    ret->updateConsVal();
  }
  return ret;
}

valInfo* ENode::consCat(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  if ((ChildCons(0, status) == VAL_CONSTANT) && (ChildCons(1, status) == VAL_CONSTANT)) {
    if (sign) TODO();
    u_cat(ret->consVal, ChildCons(0, consVal), ChildCons(0, width), ChildCons(1, consVal), ChildCons(1, width));
    ret->updateConsVal();
  } else if (!sign) {
    const int highWidth = possibleOneWidth(getChild(0));
    const int lowWidth = highWidth ? Child(1, width) : possibleOneWidth(getChild(1));
    propagateZeroHighBits(ret, highWidth + lowWidth);
  }
  return ret;
}

valInfo* ENode::consAsUInt(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  if (ChildCons(0, status) == VAL_CONSTANT) {
    if (sign) TODO();
    u_asUInt(ret->consVal, ChildCons(0, consVal), ChildCons(0, width));
    ret->updateConsVal();
  }
  return ret;
}

valInfo* ENode::consAsSInt(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  if (ChildCons(0, status) == VAL_CONSTANT) {
    if (!sign) TODO();
    s_asSInt(ret->consVal, ChildCons(0, consVal), ChildCons(0, width));
    ret->updateConsVal();
  }
  return ret;
}

valInfo* ENode::consAsClock(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  if (ChildCons(0, status) == VAL_CONSTANT) {
    if (sign) TODO();
    u_asClock(ret->consVal, ChildCons(0, consVal), ChildCons(0, width));
    ret->updateConsVal();
  }
  return ret;
}

valInfo* ENode::consAsAsyncReset(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  if (ChildCons(0, status) == VAL_CONSTANT) {
    if (sign) TODO();
    u_asAsyncReset(ret->consVal, ChildCons(0, consVal), ChildCons(0, width));
    ret->updateConsVal();
  }
  return ret;
}

valInfo* ENode::consCvt(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  if (ChildCons(0, status) == VAL_CONSTANT) {
    (sign ? s_cvt : u_cvt)(ret->consVal, ChildCons(0, consVal), ChildCons(0, width));
    ret->updateConsVal();
  }
  return ret;
}

valInfo* ENode::consNeg(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  if (ChildCons(0, status) == VAL_CONSTANT) {
    if (!sign) TODO();
    s_neg(ret->consVal, ChildCons(0, consVal), ChildCons(0, width));
    ret->updateConsVal();
  }
  return ret;
}

valInfo* ENode::consNot(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  if (ChildCons(0, status) == VAL_CONSTANT) {
    if (sign) TODO();
    u_not(ret->consVal, ChildCons(0, consVal), ChildCons(0, width));
    ret->updateConsVal();
  }
  return ret;
}

valInfo* ENode::consAndr(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  if (ChildCons(0, status) == VAL_CONSTANT) {
    if (sign) TODO();
    u_andr(ret->consVal, ChildCons(0, consVal), ChildCons(0, width));
    ret->updateConsVal();
  }
  return ret;
}

valInfo* ENode::consOrr(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  if (ChildCons(0, status) == VAL_CONSTANT) {
    if (sign) TODO();
    u_orr(ret->consVal, ChildCons(0, consVal), ChildCons(0, width));
    ret->updateConsVal();
  }
  return ret;
}

valInfo* ENode::consXorr(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  if (ChildCons(0, status) == VAL_CONSTANT) {
    if (sign) TODO();
    u_xorr(ret->consVal, ChildCons(0, consVal), ChildCons(0, width));
    ret->updateConsVal();
  }
  return ret;
}

valInfo* ENode::consPad(bool isLvalue) {
  /* no operation for UInt variable */
  if (!sign || (width <= ChildCons(0, width))) {
    return consEMap[getChild(0)];
  }
  /* SInt padding */
  valInfo* ret = new valInfo(width, sign);
  if (ChildCons(0, status) == VAL_CONSTANT) {
    (sign ? s_pad : u_pad)(ret->consVal, ChildCons(0, consVal), ChildCons(0, width), values[0]);  // n(values[0]) == width
    ret->updateConsVal();
  }
  return ret;
}

valInfo* ENode::consShl(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  int n = values[0];

  if (ChildCons(0, status) == VAL_CONSTANT) {
    if (sign) TODO();
    u_shl(ret->consVal, ChildCons(0, consVal), ChildCons(0, width), n);
    ret->updateConsVal();
  }
  return ret;
}

valInfo* ENode::consShr(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  if (ChildCons(0, status) == VAL_CONSTANT) {
    (sign ? s_shr : u_shr)(ret->consVal, ChildCons(0, consVal), ChildCons(0, width), values[0]);  // n(values[0]) == width
    ret->updateConsVal();
  } else if (!sign && !Child(0, sign)) {
    propagateZeroHighBits(ret, possibleOneWidth(getChild(0)) - values[0]);
  }
  return ret;
}
/*
  trancate the n least significant bits
  different from tail operantion defined in firrtl spec (changed in inferWidth)
*/
valInfo* ENode::consHead(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  int n = values[0];
  Assert(n >= 0, "child width %d is less than current width %d", Child(0, width), values[0]);

  if (ChildCons(0, status) == VAL_CONSTANT) {
    if (sign) TODO();
    u_head(ret->consVal, ChildCons(0, consVal), ChildCons(0, width), n);
    ret->updateConsVal();
  }
  return ret;
}

/*
  remain the n least significant bits
  different from tail operantion defined in firrtl spec (changed in inferWidth)
*/
valInfo* ENode::consTail(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  int n = MIN(width, values[0]);
  if (ChildCons(0, status) == VAL_CONSTANT) {
    if (sign) TODO();
    u_tail(ret->consVal, ChildCons(0, consVal), ChildCons(0, width), n); // u_tail remains the last n bits
    ret->updateConsVal();
  }
  return ret;
}

valInfo* ENode::consBits(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  int hi = values[0];
  int lo = values[1];

  if (ChildCons(0, status) == VAL_CONSTANT) {
    u_bits(ret->consVal, ChildCons(0, consVal), ChildCons(0, width), hi, lo);
    ret->updateConsVal();
  } else if (lo >= Child(0, width) || lo >= ChildCons(0, width)) {
    ret->setConstantByStr("0");
  } else {
    propagateZeroHighBits(ret, possibleOneWidth(getChild(0)) - lo);
  }
  return ret;
}

valInfo* ENode::consBitsNoShift(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  int hi = values[0];
  int lo = values[1];

  if (ChildCons(0, status) == VAL_CONSTANT) {
    u_bits_noshift(ret->consVal, ChildCons(0, consVal), ChildCons(0, width), hi, lo);
    ret->updateConsVal();
  } else if (lo >= Child(0, width) || lo >= ChildCons(0, width)) {
    ret->setConstantByStr("0");
  }
  return ret;
}


valInfo* ENode::consIndexInt(bool isLvalue) {
  return new valInfo(width, sign);
}

valInfo* ENode::consIndex(bool isLvalue) {
  return new valInfo(width, sign);
}

valInfo* ENode::consInt(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  std::string str;
  int base;
  std::tie(base, str) = firStrBase(strVal);
  bool needSigned = sign || (!str.empty() && str[0] == '-');
  if (needSigned) {
    sign = true;
    ret->sign = true;
  }
  ret->setConstantByStr(str, base);
  return ret;
}

valInfo* ENode::consReadMem(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  if (consMap.find(memoryNode) != consMap.end() && consMap[memoryNode]->status == VAL_CONSTANT) {
    ret->status = VAL_CONSTANT;
    mpz_set(ret->consVal, consMap[memoryNode]->consVal);
  }
  return ret;
}

valInfo* ENode::consInvalid(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  ret->status = VAL_INVALID;
  return ret;
}

valInfo* ENode::consReset(bool isLvalue) {
  valInfo* ret = new valInfo(width, sign);
  if (ChildCons(0, status) == VAL_CONSTANT) {
    if (mpz_sgn(ChildCons(0, consVal)) == 0) {
      ret->status = VAL_EMPTY;
    } else {
      ret = consEMap[getChild(1)];
    }
  }
  ret->sameConstant = consEMap[getChild(1)]->sameConstant;
  mpz_set(ret->assignmentCons, consEMap[getChild(1)]->consVal);
  return ret;
}

valInfo* ENode::consAssert() {
  valInfo* ret = new valInfo(width, sign);
  if (ChildCons(0, status) == VAL_CONSTANT && mpz_sgn(ChildCons(0, consVal)) != 0) {
    mpz_set_ui(ret->consVal, 0);
    ret->updateConsVal();
  } else if (ChildCons(1, status) == VAL_CONSTANT && mpz_sgn(ChildCons(1, consVal)) == 0) {
    mpz_set_ui(ret->consVal, 0);
    ret->updateConsVal();
  }
  return ret;
}

valInfo* ENode::consExit() {
  valInfo* ret = new valInfo(width, sign);
  if (ChildCons(0, status) == VAL_CONSTANT && mpz_sgn(ChildCons(0, consVal)) == 0) {
    mpz_set_ui(ret->consVal, 0);
    ret->updateConsVal();
  }
  return ret;
}

/* compute enode */
valInfo* ENode::computeConstant(Node* node, bool isLvalue) {
  if (consEMap.find(this) != consEMap.end()) return consEMap[this];
  if (width == 0 && !isLvalue) {
    valInfo* ret = setENodeCons(this, "0");
    consEMap[this] = ret;
    return ret;
  }
  for (ENode* childNode : child) {
    if (childNode) childNode->computeConstant(node, isLvalue);
  }
  valInfo* ret;
  if (nodePtr) {
    if (nodePtr->isArray()) {
      int beg, end;
      std::tie(beg, end) = getIdx(nodePtr);
      valInfo* array = nodePtr->computeConstant();
      if (!isLvalue && beg >= 0 && beg == end && child.size() == nodePtr->dimension.size() &&
          std::equal(child.begin(), child.end(), nodePtr->dimension.begin(),
                     [](const ENode* index, int size) {
                       return index->values[0] >= 0 && index->values[0] < size;
                     })) {
        const valInfo* member = array->getMemberInfo(beg);
        if (member && member->status == VAL_CONSTANT) {
          ret = new valInfo(width, sign);
          mpz_set(ret->consVal, member->consVal);
          ret->updateConsVal();
          consEMap[this] = ret;
          return ret;
        }
      }
      ret = array->dup(beg, end);
      ret->beg = beg;
      ret->end = end;
    } else {
      ret = nodePtr->computeConstant()->dup();
    }

    if (!isLvalue && ret->width <= BASIC_WIDTH) {
      if (ret->width > width) {
        if (ret->status == VAL_CONSTANT) {
          ret->updateConsVal();
        }
      }
    }
    ret->width = width;
    consEMap[this] = ret;
    return ret;
  }

  switch(opType) {
    case OP_ADD: ret = consAdd(isLvalue); break;
    case OP_SUB: ret = consSub(isLvalue); break;
    case OP_MUL: ret = consMul(isLvalue); break;
    case OP_DIV: ret = consDIv(isLvalue); break;
    case OP_REM: ret = consRem(isLvalue); break;
    case OP_LT:  ret = consLt(isLvalue); break;
    case OP_LEQ: ret = consLeq(isLvalue); break;
    case OP_GT:  ret = consGt(isLvalue); break;
    case OP_GEQ: ret = consGeq(isLvalue); break;
    case OP_EQ:  ret = consEq(isLvalue); break;
    case OP_NEQ: ret = consNeq(isLvalue); break;
    case OP_DSHL: ret = consDshl(isLvalue); break;
    case OP_DSHR: ret = consDshr(isLvalue); break;
    case OP_AND: ret = consAnd(isLvalue); break;
    case OP_OR:  ret = consOr(isLvalue); break;
    case OP_XOR: ret = consXor(isLvalue); break;
    case OP_CAT: ret = consCat(isLvalue); break;
    case OP_ASUINT: ret = consAsUInt(isLvalue); break;
    case OP_SEXT:
    case OP_ASSINT: ret = consAsSInt(isLvalue); break;
    case OP_ASCLOCK: ret = consAsClock(isLvalue); break;
    case OP_ASASYNCRESET: ret = consAsAsyncReset(isLvalue); break;
    case OP_CVT: ret = consCvt(isLvalue); break;
    case OP_NEG: ret = consNeg(isLvalue); break;
    case OP_NOT: ret = consNot(isLvalue); break;
    case OP_ANDR: ret = consAndr(isLvalue); break;
    case OP_ORR: ret = consOrr(isLvalue); break;
    case OP_XORR: ret = consXorr(isLvalue); break;
    case OP_PAD: ret = consPad(isLvalue); break;
    case OP_SHL: ret = consShl(isLvalue); break;
    case OP_SHR: ret = consShr(isLvalue); break;
    case OP_HEAD: ret = consHead(isLvalue); break;
    case OP_TAIL: ret = consTail(isLvalue); break;
    case OP_BITS: ret = consBits(isLvalue); break;
    case OP_BITS_NOSHIFT: ret = consBitsNoShift(isLvalue); break;
    case OP_INDEX_INT: ret = consIndexInt(isLvalue); break;
    case OP_INDEX: ret = consIndex(isLvalue); break;
    case OP_MUX: ret = consMux(isLvalue); break;
    case OP_WHEN: ret = consWhen(node, isLvalue); break;
    case OP_GROUP: ret = consGroup(node, isLvalue); break;
    case OP_INT: ret = consInt(isLvalue); break;
    case OP_READ_MEM: ret = consReadMem(isLvalue); break;
    case OP_WRITE_MEM: ret = new valInfo(width, sign); break;
    case OP_INVALID: ret = consInvalid(isLvalue); break;
    case OP_RESET: ret = consReset(isLvalue); break;
    case OP_PRINTF: ret = new valInfo(); break;
    case OP_ASSERT: ret = consAssert(); break;
    case OP_EXIT: ret = consExit(); break;
    case OP_EXT_FUNC: ret = new valInfo(width, sign); break;
    default:
      Panic();
  }
  consEMap[this] = ret;
  return ret;

}

void clearConsEMap(ExpTree* tree) {
  std::stack<ENode*> s;
  s.push(tree->getRoot());
  s.push(tree->getlval());

  while(!s.empty()) {
    ENode* top = s.top();
    s.pop();
    if (!top) continue;
    consEMap.erase(top);
    for (ENode* child : top->child) s.push(child);
  }
}

static void recomputeAllNodes() {
  while (!recomputeQueue.empty()) {
    Node* node = recomputeQueue.top();
    recomputeQueue.pop();
    uniqueRecompute.erase(node);
    node->recomputeConstant();
  }
}

void Node::recomputeConstant() {
  if (consMap.find(this) == consMap.end()) return;
  valInfo* prevVal = consMap[this];
  consMap.erase(this);
  for (ExpTree* tree : assignTree) clearConsEMap(tree);
  if (resetTree) clearConsEMap(resetTree);
  status = VALID_NODE;
  computeConstant();
  bool recomputeNext = false;
  if (consMap[this]->status != prevVal->status) {
    recomputeNext = true;
  }
  if (consMap[this]->possibleOneWidth != prevVal->possibleOneWidth) {
    recomputeNext = true;
  }
  if (consMap[this]->status == VAL_CONSTANT && prevVal->status == VAL_CONSTANT) {
    if (mpz_cmp(consMap[this]->consVal, prevVal->consVal) != 0) {
      recomputeNext = true;
    }
  }
  if (consMap[this]->sameConstant != prevVal->sameConstant ||
      (consMap[this]->sameConstant && mpz_cmp(consMap[this]->assignmentCons, prevVal->assignmentCons) != 0)) {
    recomputeNext = true;
  }
  const auto& previousMembers = prevVal->memberInfo;
  const auto& currentMembers = consMap[this]->memberInfo;
  if (previousMembers.size() != currentMembers.size() ||
      !std::equal(previousMembers.begin(), previousMembers.end(), currentMembers.begin(),
                  [](const valInfo* previous, const valInfo* current) {
                    if (!previous || !current) return previous == current;
                    return previous->status == current->status &&
                           (current->status != VAL_CONSTANT ||
                            mpz_cmp(current->consVal, previous->consVal) == 0);
                  })) {
    recomputeNext = true;
  }
  if (type == NODE_REG_DST) {
    // A resolved condition can turn a dynamic next-state expression into
    // a self-reference without changing the cached value status.
    addRecompute(getSrc());
  } else if (recomputeNext) {
    for (Node* nextNode : next) addRecompute(nextNode);
  }
}

valInfo* Node::computeConstantArray() {
  valInfo* ret = new valInfo(width, sign);
  std::set<int> allIdx;
  bool anyVarIdx = false;
  for (ExpTree* tree : assignTree) {
    std::string lvalue = name;
    if (tree->getlval()) {
      for (ENode* lchild : tree->getlval()->child) lchild->computeConstant(this, true);
      tree->getRoot()->computeConstant(this, false);
      int beg, end;
      std::tie(beg, end) = tree->getlval()->getIdx(this);
      if (beg < 0) anyVarIdx = true;
      else {
        for (int i = beg; i <= end; i ++) {
          if (allIdx.find(i) != allIdx.end()) anyVarIdx = true;
          allIdx.insert(i);
        }
      }
    } else {
      display();
      TODO();
    }
  }

  if (!anyVarIdx) {
    int num = arrayEntryNum();
    ret->memberInfo.resize(num, nullptr);
    for (ExpTree* tree : assignTree) {
      int infoIdxBeg, infoIdxEnd;
      std::tie(infoIdxBeg, infoIdxEnd) = tree->getlval()->getIdx(this);
      if (infoIdxBeg == infoIdxEnd) {
        ret->memberInfo[infoIdxBeg] = consEMap[tree->getRoot()];
      } else if (consEMap[tree->getRoot()]->status == VAL_CONSTANT) {
        for (int i = 0; i <= infoIdxEnd - infoIdxBeg; i ++) ret->memberInfo[infoIdxBeg + i] = consEMap[tree->getRoot()];
      } else if (consEMap[tree->getRoot()]->memberInfo.size() != 0) {
        for (int i = 0; i <= infoIdxEnd - infoIdxBeg; i ++) {
          ret->memberInfo[infoIdxBeg + i] = consEMap[tree->getRoot()]->getMemberInfo(i);
        }
      }
    }

    for (ExpTree* tree : assignTree) {
      int infoIdxBeg, infoIdxEnd;
      std::tie(infoIdxBeg, infoIdxEnd) = tree->getlval()->getIdx(this);
      if (infoIdxBeg == infoIdxEnd) {
        ret->memberInfo[infoIdxBeg] = consEMap[tree->getRoot()];
      } else if (consEMap[tree->getRoot()]->status == VAL_CONSTANT) {
        for (int i = 0; i <= infoIdxEnd - infoIdxBeg; i ++)
          ret->memberInfo[infoIdxBeg + i] = consEMap[tree->getRoot()];
      } else if (consEMap[tree->getRoot()]->memberInfo.size() != 0) {
        for (int i = 0; i <= infoIdxEnd - infoIdxBeg; i ++) {
          ret->memberInfo[infoIdxBeg + i] = consEMap[tree->getRoot()]->getMemberInfo(i);
        }
      }
    }

    mpz_t sameConsVal;
    mpz_init(sameConsVal);
    bool isStart = true;
    bool isSame = true;
    for (int i = 0; i < num; i++) {
      if (!ret->memberInfo[i] || ret->memberInfo[i]->status != VAL_CONSTANT) {
        isSame = false;
        break;
      }
      if (isStart) {
        mpz_set(sameConsVal, ret->memberInfo[i]->consVal);
        isStart = false;
      }
      if (mpz_cmp(sameConsVal, ret->memberInfo[i]->consVal) != 0) {
        isSame = false;
        break;
      }
    }
    if (isSame) {
      ret->status = VAL_CONSTANT;
      mpz_set(ret->consVal, sameConsVal);
      status = CONSTANT_NODE;
    }

  }

  consMap[this] = ret;
  return ret;
}

void graph::constantMemory() {
  int num = 0;
  mpz_t val;
  mpz_init(val);
  while (1) {
    for (Node* mem : memory) {
      bool isConstant = true;
      bool isFirst = true;
      for (Node* port : mem->member) {
        if (port->type == NODE_WRITER || port->type == NODE_READWRITER) {
          valInfo* info = consMap[port];
          if (port->status == CONSTANT_NODE || info->sameConstant) {
            if (isFirst) {
              mpz_set(val, info->assignmentCons);
              isFirst = false;
            } else if (mpz_cmp(info->assignmentCons, val) == 0) {

            } else {
              isConstant = false;
              break;
            }
          } else {
            isConstant = false;
            break;
          }
        }
      }
      if (isConstant) {
        num ++;
        for (Node* port : mem->member) {
          if (port->type == NODE_READER) {
            setNodeCons(port, mpz_get_str(NULL, 16, val));
            for (Node* next : port->next) {
              if (consMap.find(next) != consMap.end()) addRecompute(next);
            }
          } else if (port->type == NODE_WRITER) {
            setNodeCons(port, mpz_get_str(NULL, 16, val));
          } else TODO();
        }
        mem->status = CONSTANT_NODE;
        setNodeCons(mem, mpz_get_str(NULL, 16, val));
      }
    }
    if (recomputeQueue.empty()) break;
    recomputeAllNodes();
    memory.erase(
      std::remove_if(memory.begin(), memory.end(), [this](Node* n){
        if (n->status != CONSTANT_NODE) return false;
        if (semanticNodeExchange) {
          char* literal = mpz_get_str(nullptr, 10, consMap.at(n)->consVal);
          semanticNodeExchange->lowerConstant(n, "constant_memory", literal);
          free(literal);
        }
        return true;
      }),
        memory.end()
    );
  }
  printf("[constantNode] find %d constant memories\n", num);
}

static bool holdsRegister(ENode* root, const Node* source) {
  if (!root) return false;
  if (root->getNode()) {
    return root->getNode() == source && root->getChildNum() == 0 &&
           root->width == source->width && root->sign == source->sign;
  }
  if (root->opType != OP_WHEN && root->opType != OP_MUX) return false;
  const auto* condition = consEMap.at(root->getChild(0));
  if (condition->status == VAL_CONSTANT)
    return holdsRegister(root->getChild(mpz_sgn(condition->consVal) == 0 ? 2 : 1), source);
  return holdsRegister(root->getChild(1), source) && holdsRegister(root->getChild(2), source);
}

valInfo* Node::computeRegConstant() {
  valInfo* resetInfo = resetTree ? resetTree->getRoot()->computeConstant(this, false) : nullptr;
  Assert(assignTree.size() == 1, "invalid update tree for reg %s\n", name.c_str());
  valInfo* updateInfo = assignTree.back()->getRoot()->computeConstant(this, false);
  auto* dst = getDst();
  if (!isArray() && resetInfo && resetInfo->status != VAL_EMPTY &&
      dst->assignTree.size() == 1 && resetTree->getRoot()->opType == OP_RESET) {
    auto* resetValue = resetTree->getRoot()->getChild(1);
    const auto* initial = consEMap.at(resetValue);
    if (initial->status == VAL_CONSTANT && holdsRegister(dst->assignTree.front()->getRoot(), this)) {
      auto* constant = new valInfo(width, sign);
      mpz_set(constant->consVal, initial->consVal);
      constant->updateConsVal();
      status = dst->status = CONSTANT_NODE;
      consMap[this] = consMap[dst] = constant;
      return constant;
    }
  }
  if (resetInfo && resetInfo->status == VAL_CONSTANT) {
    status = CONSTANT_NODE;
    consMap[this] = resetInfo;
    getDst()->status = CONSTANT_NODE;
    consMap[getDst()] = resetInfo;
  } else if (consMap[getDst()]->status == VAL_EMPTY) {
    valInfo* dstInfo = consMap[getDst()];
    if (!resetInfo || resetInfo->status == VAL_EMPTY) {
      dstInfo->setConstantByStr("0");
    } else {
      Assert(resetInfo->sameConstant, "invalid reset in node %s", name.c_str());
      dstInfo->status = VAL_CONSTANT;
      mpz_set(dstInfo->consVal, resetInfo->assignmentCons);
      dstInfo->updateConsVal();
    }
    status = CONSTANT_NODE;
    consMap[this] = dstInfo;
    getDst()->status = CONSTANT_NODE;
    consMap[getDst()] = dstInfo;
  } else {
    if (resetInfo && resetInfo->status == VAL_EMPTY) {
      consMap[this] = new valInfo(width, sign);
    }
    if ((updateInfo->status == VAL_CONSTANT || (updateInfo->sameConstant && updateInfo->directUpdate)) && cons_resetConsEq(updateInfo, resetInfo)) {
      status = CONSTANT_NODE;
      valInfo* regConst = new valInfo(width, sign);
      if (updateInfo->status == VAL_CONSTANT) {
        mpz_set(regConst->consVal, updateInfo->consVal);
      } else {
        mpz_set(regConst->consVal, updateInfo->assignmentCons);
      }
      regConst->updateConsVal();
      consMap[this] = regConst;
      getDst()->status = CONSTANT_NODE;
      consMap[getDst()] = regConst;
    } else if (updateInfo->status == VAL_CONSTANT) { // dst is constant but not equals to reset val
      Assert(resetTree->getRoot()->opType == OP_RESET, "invalid tree");
      if (reset == ASYRESET) {
        status = VALID_NODE;
        consMap[this] = new valInfo(width, sign);
      } else if (reset == UINTRESET) {
        status = VALID_NODE;
        getDst()->status = VALID_NODE;
        consMap[getDst()] = consMap[this] = new valInfo(width, sign);
        for (ExpTree* tree : assignTree) clearConsEMap(tree);
      }
    } else {
      consMap[this] = new valInfo(width, sign);
    }
  }
  return consMap[this];
}

valInfo* Node::computeConstant() {
  if (consMap.find(this) != consMap.end()) return consMap[this];
  if (computeInfo) {
    consMap[this] = computeInfo;
    return computeInfo;
  }

  // External modules (including DiffExt*) are side-effectful; keep their inputs alive.
  if (isExt()) {
    valInfo* ret = new valInfo(width, sign);
    ret->status = VAL_EXT;
    if (globalConfig.LogLevel > 1) {
      fprintf(stderr, "[ConstEval] %s treated as EXT (line=%d)\n", name.c_str(), __LINE__);
    }
    consMap[this] = ret;
    return ret;
  }

  Assert(status != DEAD_NODE, "compute constant deadNode %s\n", name.c_str());
  if (width == 0) {
    status = CONSTANT_NODE;
    valInfo* consInfo = new valInfo(width, sign);
    consInfo->setConstantByStr("0");
    consMap[this] = consInfo;
    return consInfo;
  }
  if (type == NODE_REG_SRC) return computeRegConstant();
  if (isArray()) {
    return computeConstantArray();
  }
  if (assignTree.size() == 0) {
    valInfo* ret = new valInfo(width, sign);
    bool feedsExt = false;
    for (Node* nxt : next) {
      if (nxt->isExt()) { feedsExt = true; break; }
    }
    if (type == NODE_OTHERS) {
      if (feedsExt) {
        ret->status = VAL_EXT;
        status = VALID_NODE;
      } else {
        status = CONSTANT_NODE;
        ret->setConstantByStr("0");
      }
    } else if (type == NODE_REG_DST) {
      ret->status = VAL_EMPTY;
    }
    if (globalConfig.LogLevel > 1) {
      fprintf(stderr, "[ConstEval] %s assignTree empty -> status=%d feedsExt=%d type=%d line=%d\n",
              name.c_str(), ret->status, feedsExt, type, __LINE__);
    }
    consMap[this] = ret;
    return ret;
  }
  valInfo* ret = nullptr;
  for (size_t i = 0; i < assignTree.size(); i ++) {
    ExpTree* tree = assignTree[i];
    valInfo* info = tree->getRoot()->computeConstant(this, false);
    if ((info->status != VAL_INVALID && info->status != VAL_EMPTY) || (i == (assignTree.size() - 1) && !ret)) ret = info;
  }
  if (globalConfig.LogLevel > 1) {
    fprintf(stderr, "[ConstEval] %s aggregate assignTree status=%d sameConst=%d line=%d\n",
            name.c_str(), ret ? ret->status : -1, ret ? ret->sameConstant : 0, __LINE__);
  }
  bool feedsExt = false;
  for (Node* nxt : next) {
    if (nxt->isExt()) { feedsExt = true; break; }
  }
  if (feedsExt && (ret->status == VAL_INVALID || ret->status == VAL_EMPTY || ret->status == VAL_VALID)) {
    if (globalConfig.LogLevel > 1) {
      fprintf(stderr, "[ConstEval] %s feeds EXT -> promote to VAL_EXT (prevStatus=%d line=%d)\n",
              name.c_str(), ret->status, __LINE__);
    }
    ret->status = VAL_EXT;
  }
  if (type == NODE_OTHERS && (ret->status == VAL_INVALID || ret->status == VAL_EMPTY)) {
    if (globalConfig.LogLevel > 1) {
      fprintf(stderr, "[ConstEval] %s type=NODE_OTHERS default to const 0 (prevStatus=%d line=%d)\n",
              name.c_str(), ret->status, __LINE__);
    }
    ret->setConstantByStr("0");
  }
  if (assignTree.size() > 1 && ret->directUpdate) {
    ret = ret->dup();
    ret->directUpdate = false;
  }
  if (ret->status == VAL_CONSTANT) {
    status = CONSTANT_NODE;
  } else {
    if (assignTree.size() > 1 && ret->sameConstant) {
      mpz_t sameConsVal;
      mpz_init(sameConsVal);
      bool isStart = true, isSame = true;
      for (ExpTree* tree : assignTree) {
        valInfo* info = tree->getRoot()->computeConstant(this, false);
        if (isStart) {
          mpz_set(sameConsVal, info->assignmentCons);
          isStart = false;
        }
        if (!info->sameConstant || mpz_cmp(sameConsVal, info->assignmentCons) != 0) {
          isSame = false;
          break;
        }
      }
      if (!isSame) {
        ret = new valInfo();
      }
    }

  }
  ret->width = width;
  ret->sign = sign;
  consMap[this] = ret;
  return ret;
}

bool isConsZero(ENode* enode) {
  if (!enode) return false;
  if (consEMap.find(enode) == consEMap.end()) return false;
  if (consEMap[enode]->status != VAL_CONSTANT) return false;
  if (mpz_sgn(consEMap[enode]->consVal) == 0) return true;
  return false;
}

bool isConsNoZero(ENode* enode) {
  if (!enode) return false;
  if (consEMap.find(enode) == consEMap.end()) return false;
  if (consEMap[enode]->status != VAL_CONSTANT) return false;
  if (mpz_sgn(consEMap[enode]->consVal) != 0) return true;
  return false;
}

ENode* whenChildInvalid(ENode* enode) {
  if (!enode->getChild(1) || !enode->getChild(2)) return nullptr;
  if (consEMap.find(enode->getChild(1)) == consEMap.end() || consEMap.find(enode->getChild(2)) == consEMap.end()) return nullptr;
  if(consEMap[enode->getChild(1)]->status == VAL_INVALID) return enode->getChild(2);
  if(consEMap[enode->getChild(2)]->status == VAL_INVALID) return enode->getChild(1);
  return nullptr;
}

void ExpTree::updateNewChild(ENode* parent, ENode* child, int idx) {
  if (parent) parent->child[idx] = child;
  else if (idx < 0) setlval(child);
  else setRoot(child);
}

static bool enodeConstant(ENode* enode) {
  if (!enode) return false;
  return consEMap.find(enode) != consEMap.end() && consEMap[enode]->status == VAL_CONSTANT;
}

void ExpTree::removeConstant(const char* ownerName, SemanticNodeExchange* trace, Node* owner) {
  auto logChange = [&](const char* reason, const ENode* target, int line) {
    if (globalConfig.LogLevel > 1) {
      fprintf(stderr, "[RemoveConstant] %s: %s (op=%d width=%d line=%d)\n",
              ownerName ? ownerName : "(unknown)", reason,
              target ? target->opType : -1, target ? target->width : -1, line);
    }
  };
  std::stack<std::tuple<ENode*, ENode*, int>> s;
  Assert(getRoot(), "emptyRoot");
  s.push(std::make_tuple(getRoot(), nullptr, 0));
  if (getlval()) s.push(std::make_tuple(getlval(), nullptr, -1));
  while (!s.empty()) {
    ENode* top, *parent;
    int idx;
    std::tie(top, parent, idx) = s.top();
    s.pop();
    bool remove = false;
    ENode* enodePtr = nullptr;

    if (enodeConstant(top)) {
      logChange("fold enode to constant", top, __LINE__);
      if (parent && parent->opType == OP_INDEX) {
          auto indexValue = mpz_get_ui(consEMap[top]->consVal);
          if (trace) trace->foldExpression(owner, "constant_index", parent, OP_INDEX_INT,
                                          std::to_string(indexValue).c_str());
          Assert(parent->child.size() == 1, "opIndex with child %ld\n", top->child.size());
          parent->opType = OP_INDEX_INT;
          parent->values.push_back(indexValue);
          parent->child.clear();
          continue;
      } else {
        std::string literal = mpz_get_str(NULL, 10, consEMap[top]->consVal);
        if (trace && (top->opType != OP_INT || top->strVal != literal ||
                      top->sign != consEMap[top]->sign || !top->child.empty() || top->nodePtr))
          trace->foldExpression(owner, "fold_expression_to_constant", top, OP_INT, literal.c_str());
        top->nodePtr = nullptr;
        top->opType = OP_INT;
        top->child.clear();
        top->sign = consEMap[top]->sign;
        top->strVal = std::move(literal);
      }
    } else if ((top->opType == OP_MUX || top->opType == OP_WHEN) && enodeConstant(top->getChild(0))) {
      valInfo* condInfo = consEMap[top->getChild(0)];
      bool condZero = condInfo && condInfo->status == VAL_CONSTANT && (mpz_cmp_ui(condInfo->consVal, 0) == 0);
      logChange(condZero ? "prune mux/when with const 0 cond" : "prune mux/when with const non-zero cond", top, __LINE__);
      valInfo* info = consEMap[top->getChild(0)];
      ENode* replacement = top->getChild(mpz_cmp_ui(info->consVal, 0) == 0 ? 2 : 1);
      if (trace) trace->rewrite(owner, "constant_mux_condition", top, replacement, parent, idx);
      updateNewChild(parent, replacement, idx);
      remove = true;
    } else if (top->opType == OP_WHEN && (enodePtr = whenChildInvalid(top))) {
      logChange("prune when with invalid child", top, __LINE__);
      if (trace) trace->rewrite(owner, "invalid_when_arm", top, enodePtr, parent, idx);
      updateNewChild(parent, enodePtr, idx);
      remove = true;
    } else if ((top->opType == OP_MUX || top->opType == OP_WHEN) && top->width == 1 && isConsNoZero(top->getChild(1)) && isConsZero(top->getChild(2))) {
      logChange("prune mux/when with true/false constant branches", top, __LINE__);
      if (trace) trace->rewrite(owner, "boolean_mux_arms", top, top->getChild(0), parent, idx);
      updateNewChild(parent, top->getChild(0), idx);
      remove = true;
    } else if (top->opType == OP_OR && (isConsZero(top->getChild(0)) || isConsZero(top->getChild(1)))) {
      logChange("simplify or with constant operand", top, __LINE__);
      if (isConsZero(top->getChild(0))) {
        ENode* newChild = top->getChild(1);
        if (top->width > top->getChild(1)->width) {
          newChild = new ENode(OP_PAD);
          newChild->addVal(top->width);
          newChild->width = top->width;
          newChild->addChild(top->getChild(1));
        }
        if (trace) trace->rewrite(owner, "or_with_zero", top, newChild, parent, idx);
        updateNewChild(parent, newChild, idx);
      } else {
        ENode* newChild = top->getChild(0);
        if (top->width > top->getChild(0)->width) {
          newChild = new ENode(OP_PAD);
          newChild->addVal(top->width);
          newChild->width = top->width;
          newChild->addChild(top->getChild(0));
        }
        if (trace) trace->rewrite(owner, "or_with_zero", top, newChild, parent, idx);
        updateNewChild(parent, newChild, idx);
      }
      remove = true;
    } else if (top->opType == OP_AND) {
      if (enodeConstant(top->getChild(0)) && top->getChild(0)->width == top->getChild(1)->width && allOnes(consEMap[top->getChild(0)]->consVal, top->getChild(0)->width)) {
        logChange("simplify and with all-ones lhs", top, __LINE__);
        if (trace) trace->rewrite(owner, "and_with_all_ones", top, top->getChild(1), parent, idx);
        updateNewChild(parent, top->getChild(1), idx);
        remove = true;
      } else if (enodeConstant(top->getChild(1)) && top->getChild(0)->width == top->getChild(1)->width && allOnes(consEMap[top->getChild(1)]->consVal, top->getChild(1)->width)) {
        logChange("simplify and with all-ones rhs", top, __LINE__);
        if (trace) trace->rewrite(owner, "and_with_all_ones", top, top->getChild(0), parent, idx);
        updateNewChild(parent, top->getChild(0), idx);
        remove = true;
      }
    }

    if (!remove) {
      for (size_t i = 0; i < top->child.size(); i ++) {
        if (top->child[i]) s.push(std::make_tuple(top->child[i], top, i));
      }
    } else {
      ENode* childENode = parent ? parent->getChild(idx) : root;
      if (childENode) s.push(std::make_tuple(childENode, parent, idx));
    }
  }
}

void graph::constantAnalysis() {
  auto* trace = semanticNodeExchange;
  for (SuperNode* super : sortedSuper) {
    for (Node* n : super->member) {
      consMap[n] = new valInfo(n->width, n->sign);
      addRecompute(n);
    }
  }
  recomputeAllNodes();
  constantMemory();
  /* remove constant nodes */
  int consNum = 0;
  for (SuperNode* super : sortedSuper) {
    for (Node* member : super->member) {
      if (member->status == CONSTANT_NODE) {
        consNum ++;
        member->computeInfo = consMap[member];
        member->computeInfo->updateConsVal();
      }
    }
  }

  /* update assignTree */
  for (SuperNode* super : sortedSuper) {
    for (Node* member : super->member) {
      if (member->status == CONSTANT_NODE) {
        if (globalConfig.LogLevel > 0 || globalConfig.DumpConstStatus) {
          fprintf(stderr, "[ConstantAnalysis] mark constant: %s status=%d\n", member->name.c_str(), member->computeInfo ? member->computeInfo->status : -1);
        }
        member->assignTree.clear();
        ENode* enode = allocIntEnode(member->width, mpz_get_str(NULL, 10, member->computeInfo->consVal), member->sign);
        if (trace) trace->lowerConstant(member, "constant_node", enode->strVal.c_str());
        enode->computeInfo = member->computeInfo;
        member->assignTree.push_back(new ExpTree(enode, member));
        if (member->type == NODE_SPECIAL) { // set to NODE_OTHERS to enable removeDeadNode
          member->type = NODE_OTHERS;
        }
        if (member->resetTree) {
          member->resetTree = nullptr;
          member->reset = ZERO_RESET;
        }
        continue;
      }
      for (size_t i = 0; i < member->assignTree.size(); i ++) {
        ExpTree* tree = member->assignTree[i];
        valInfo* info = tree->getRoot()->computeConstant(member, false);
        if (globalConfig.LogLevel > 1) {
          fprintf(stderr, "[ConstantAnalysis] %s assignTree[%zu/%zu] eval status=%d sameConst=%d width=%d line=%d\n",
                  member->name.c_str(), i, member->assignTree.size(), info->status, info->sameConstant, info->width, __LINE__);
        }
        if (info->status == VAL_EMPTY) {
          if (trace) trace->rewrite(member, "empty_assignment", tree->getRoot(), nullptr);
          if (globalConfig.LogLevel > 1) {
            fprintf(stderr, "[ConstantAnalysis] %s assignTree[%zu/%zu] removed (VAL_EMPTY, line=%d)\n",
                    member->name.c_str(), i, member->assignTree.size(), __LINE__);
          }
          member->assignTree.erase(member->assignTree.begin() + i);
          i --;
        } else if (!member->isArray() && (i < member->assignTree.size() - 1) && (info->status == VAL_INVALID || info->status == VAL_CONSTANT)) {
          ENode* enode;
          if (info->status == VAL_CONSTANT) {
            enode = allocIntEnode(info->width, mpz_get_str(NULL, 10, info->consVal), info->sign);
          } else {
            enode = new ENode(OP_INVALID);
          }
          if (globalConfig.LogLevel > 1) {
            fprintf(stderr, "[ConstantAnalysis] %s assignTree[%zu/%zu] replaced with filler (status=%d line=%d)\n",
                    member->name.c_str(), i, member->assignTree.size(), info->status, __LINE__);
          }
          if (trace) trace->rewrite(member, "propagate_assignment_into_when", tree->getRoot(), enode);
          fillEmptyWhen(member->assignTree[i+1], enode);
          member->assignTree.erase(member->assignTree.begin() + i);
          i --;
        } else {
          if (globalConfig.LogLevel > 1) {
            fprintf(stderr, "[ConstantAnalysis] %s assignTree[%zu/%zu] keep tree and fold constants (status=%d sameConst=%d line=%d)\n",
                    member->name.c_str(), i, member->assignTree.size(), info->status, info->sameConstant, __LINE__);
          }
          tree->removeConstant(member->name.c_str(), trace, member);
        }
      }
      member->assignTree.erase(
      std::remove_if(member->assignTree.begin(), member->assignTree.end(),
        [](ExpTree* tree){ return !tree->getRoot(); }),
        member->assignTree.end()
      );
      if (member->resetTree) {
        std::string resetTag = member->name + ".reset";
        member->resetTree->removeConstant(resetTag.c_str(), trace, member);
      }
    }
  }

  if (globalConfig.DumpConstStatus) {
    std::string path = globalConfig.OutputDir + "/" + name + "_ConstStatus.json";
    std::ofstream ofs(path);
    ofs << "{\n  \"nodes\": [\n";
    bool first = true;
    for (SuperNode* super : sortedSuper) {
      for (Node* member : super->member) {
        auto it = consMap.find(member);
        if (it == consMap.end()) continue;
        if (!first) ofs << ",\n";
        first = false;
        ofs << "    {\"name\": \"" << jsonEscape(member->name) << "\", "
            << "\"valStatus\": " << it->second->status << "}";
      }
    }
    ofs << "\n  ]\n}\n";
  }

  removeNodes(CONSTANT_NODE);
  regsrc.erase(
    std::remove_if(regsrc.begin(), regsrc.end(), [](const Node* n){ return n->status == CONSTANT_NODE; }),
        regsrc.end()
  );

  reconnectAll();
  if (trace) trace->commitPass();

  size_t optimizeNodes = countNodes();
  printf("[constantNode] find %d constantNodes (total %ld)\n", consNum, optimizeNodes);

}
