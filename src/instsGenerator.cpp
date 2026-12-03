/*
  Generator instructions for every nodes in sortedSuperNodes
  merge constantNode into here
*/

#include <map>
#include <gmp.h>
#include <queue>
#include <stack>
#include <tuple>
#include <utility>

#include "common.h"
#include "graph.h"
#include "opFuncs.h"
#include "util.h"

#define MUX_OPT true

#define Child(id, name) getChild(id)->name
#define ChildInfo(id, name) getChild(id)->computeInfo->name

#define INVALID_LVALUE "INVALID_STR"
#define IS_INVALID_LVALUE(name) (name == INVALID_LVALUE)

static int countArrayIndex(std::string name);
static bool isSubArray(std::string name, Node* node);
void fillEmptyWhen(ExpTree* newTree, ENode* oldNode);
std::string idx2Str(Node* node, int idx, int dim);

int maxConcatNum = 0;

static bool mpzOutOfBound(mpz_t& val, int width) {
  mpz_t tmp;
  mpz_init(tmp);
  mpz_set_ui(tmp, 1);
  mpz_mul_2exp(tmp, tmp, width);
  mpz_sub_ui(tmp, tmp, 1);
  if (mpz_cmp(val, tmp) > 0) return true;
  return false;
}

std::string legalCppCons(std::string str) {
  if (str.length() <= 16) return "0x" + str;
  int concatNum = (str.length() + 15) / 16;
  std::string ret;
  for (int i = concatNum - 1; i >= 0; i --) {
    ret += "0x" + str.substr(MAX(0, (int)str.length() - (i + 1) * 16), MIN(16, (int)str.length() - i * 16));
    if (i != 0) ret += ", ";
  }
  maxConcatNum = MAX(maxConcatNum, concatNum);
  return format("UINT_CONCAT%d(%s)", concatNum, ret.c_str());
}

static std::string addBracket(std::string str) {
  if (str.length() > 0 && str[0] == '(') return str;
  return "(" + str + ")";
}

static std::string getConsStr(mpz_t& val) {
  std::string str = mpz_get_str(NULL, 16, val);
  return legalCppCons(str);
}
bool allOnes(mpz_t& val, int width) {
  mpz_t tmp;
  mpz_init(tmp);
  mpz_set_ui(tmp, 1);
  mpz_mul_2exp(tmp, tmp, width);
  mpz_sub_ui(tmp, tmp, 1);
  return mpz_cmp(val, tmp) == 0;
}
/* return: 0 - same size, positive - the first is larger, negative - the second is larger  */
static int typeCmp(int width1, int width2) {
  int bits1 = widthBits(width1);
  int bits2 = widthBits(width2);
  return bits1 - bits2;
}

static std::string upperCast(int width1, int width2, bool sign) {
  if (typeCmp(width1, width2) > 0) { 
    return Cast(width1, sign);
  }
  return "";
}

static std::string rangeMask(int hi, int lo) {
  return "(" + bitMask(hi +1) +
          shiftBits(lo, ShiftDir::Right) +
          shiftBits(lo, ShiftDir::Left) +
          ")";
}

bool memberValid(valInfo* info, size_t num) {
  if (info->memberInfo.size() != num) return false;
  bool ret = true;
  for (valInfo* member : info->memberInfo) {
    if (!member) ret = false;
  }
  return ret;
}
/* 0 : not all constant; 1 : constant but not equal; 2: equal constant*/
int memberConstant(valInfo* info) {
  int ret = 2;
  mpz_t val;
  mpz_init(val);
  bool isStart = true;
  for (valInfo* member : info->memberInfo) {
    if (member->status != VAL_CONSTANT) return 0; // not all constant
    if (isStart) {
      isStart = false;
      mpz_set(val, member->consVal);
    }
    if (mpz_cmp(val, member->consVal) != 0) ret = 1;
  }
  return ret;
}

static std::string arrayElementValue(Node* node, valInfo* rinfo) {
  if (node->sign && node->width != rinfo->width) {
    // Normalize the retained sign bit to the C++ storage width, both when
    // truncating a signed element and when extending one from unsigned storage.
    int shift = widthBits(node->width) - MIN(node->width, rinfo->width);
    return format("(%s(%s(%s)%s)%s)",
                  Cast(node->width, true).c_str(), Cast(node->width, false).c_str(),
                  rinfo->valStr.c_str(), shiftBits(shift, ShiftDir::Left).c_str(),
                  shiftBits(shift, ShiftDir::Right).c_str());
  }
  if (node->width < rinfo->width) {
    return format("(%s & %s)", rinfo->valStr.c_str(), bitMask(node->width).c_str());
  }
  return rinfo->valStr;
}

static std::string constantAssign(std::string lvalue, int dimIdx, Node* node, valInfo* rinfo) {
  std::string ret;
  if(node->width <= BASIC_WIDTH && mpz_sgn(rinfo->consVal) == 0) {
    ret = format("memset(%s, 0, sizeof(%s));", lvalue.c_str(), lvalue.c_str());
  } else {
    std::string idxStr, bracket;
    for (size_t i = 0; i < node->dimension.size() - dimIdx; i ++) {
      ret += format("for(int i%ld = 0; i%ld < %d; i%ld ++) {\n", i, i, node->dimension[i + dimIdx], i);
      idxStr += "[i" + std::to_string(i) + "]";
      bracket += "}\n";
    }
    ret += format("%s%s = %s;\n", lvalue.c_str(), idxStr.c_str(), arrayElementValue(node, rinfo).c_str());
    ret += bracket;
  }
  return ret;
}

static std::string arrayCopy(std::string lvalue, Node* node, valInfo* rinfo, int dimIdx = -1) {
  std::string ret;
  int num = 1;
  if (dimIdx < 0) dimIdx = countArrayIndex(lvalue);
  for (size_t i = dimIdx; i < node->dimension.size(); i ++) num *= node->dimension[i];
  if (rinfo->status == VAL_CONSTANT) {
    ret = constantAssign(lvalue, dimIdx, node, rinfo);
  } else if (memberValid(rinfo, num)) {
    int consType = memberConstant(rinfo);
    if (consType == 0 || consType == 1) {
      for (int i = 0; i < num; i ++) {
        valInfo* assignInfo = rinfo->getMemberInfo(i);
        ret += format("%s%s = %s;\n", lvalue.c_str(), idx2Str(node, i, dimIdx).c_str(), arrayElementValue(node, assignInfo).c_str());
      }
    } else if (consType == 2) {
      ret = constantAssign(lvalue, dimIdx, node, rinfo->memberInfo[0]);
    } else Panic();

  } else if (node->dimension.size() - dimIdx == 1 && rinfo->isArrayRef() &&
             node->width >= rinfo->width && widthBits(node->width) == widthBits(rinfo->width) &&
             (!node->sign || node->width == rinfo->width)) {
    /* A loop per copy gives the C++ compiler a basic block per assignment, and
       its value numbering scans those superlinearly. One block copy is
       equivalent here: a bare reference over a single dimension is contiguous,
       cannot overlap the destination since a register splits into current and
       next state. Element storage sizes must agree, and neither truncation nor
       sign extension may be needed. The count comes from the dimension rather
       than sizeof, which keeps a prefix copy exact. */
    ret = format("memcpy(%s, %s, %d * sizeof(%s[0]));",
                 lvalue.c_str(), rinfo->arrayRef().c_str(), num, lvalue.c_str());
  } else {
    std::string idxStr, bracket;
    for (size_t i = 0; i < node->dimension.size() - dimIdx; i ++) {
      ret += format("for(int i%ld = 0; i%ld < %d; i%ld ++) { ", i, i, node->dimension[i + dimIdx], i);
      idxStr += "[i" + std::to_string(i) + "]";
      bracket += "}";
    }
    ret += format("%s%s = %s; ", lvalue.c_str(), idxStr.c_str(), arrayElementValue(node, rinfo).c_str());
    ret += bracket;
  }
  return ret;
}

static int countArrayIndex(std::string name) {
  int count = 0;
  size_t idx = 0;
  int midSquare = 0;
  for(idx = 0; idx < name.length(); ) {
    if (name[idx] == '[') {
      idx ++;
      while (idx < name.length()) {
        if (name[idx] == '[') midSquare ++;
        if (name[idx] == ']') {
          if (midSquare == 0) {
            count ++;
            break;
          } else {
            midSquare --;
          }
        }
        idx ++;
      }
    }
    idx ++;
  }
  return count;
}

bool resetConsEq(valInfo* dstInfo, Node* regsrc) {
  if (!regsrc->resetTree) return true;
  valInfo* info = regsrc->resetTree->getRoot()->compute(regsrc, regsrc->name.c_str(), true);
  if (info->status == VAL_EMPTY) return true;
  mpz_t consVal;
  mpz_init(consVal);
  mpz_set(consVal, dstInfo->status == VAL_CONSTANT ? dstInfo->consVal : dstInfo->assignmentCons);
  if (info->status == VAL_CONSTANT && mpz_cmp(info->consVal, consVal) == 0) return true;
  if (info->sameConstant && mpz_cmp(info->assignmentCons, consVal) == 0) return true;
  return false;
}

static bool isSubArray(std::string name, Node* node) {
  size_t count = countArrayIndex(name);
  Assert(count <= node->dimension.size(), "invalid array %s in %s", name.c_str(), node->name.c_str());
  return node->dimension.size() != count;
}

valInfo* ENode::instsMux(Node* node, std::string lvalue, bool isRoot) {
  /* cond is constant */
  if (ChildInfo(0, status) == VAL_CONSTANT) {
    if (mpz_cmp_ui(ChildInfo(0, consVal), 0) == 0) computeInfo = getChild(2)->computeInfo;
    else computeInfo = getChild(1)->computeInfo;
    return computeInfo;
  }
  if (ChildInfo(1, status) == VAL_CONSTANT && ChildInfo(2, status) == VAL_CONSTANT) {
    if (ChildInfo(1, valStr) == ChildInfo(2, valStr)) {
      computeInfo = getChild(1)->computeInfo;
      return computeInfo;
    }
  }
  if (isSubArray(lvalue, node) || node->width > BASIC_WIDTH) return instsWhen(node, lvalue, isRoot);

  /* not constant */
  valInfo* ret = computeInfo;
  ret->opNum = ChildInfo(0, opNum) + ChildInfo(1, opNum) + ChildInfo(2, opNum) + 1;

  if (width == 1 && !sign) {
    if (ChildInfo(1, status) == VAL_CONSTANT && ChildInfo(2, status) == VAL_CONSTANT) {
      if (mpz_sgn(ChildInfo(1, consVal)) != 0 && mpz_sgn(ChildInfo(2, consVal)) == 0) { // cond ? 1 : 0  = cond
        ret->valStr = ChildInfo(0, valStr);
      } else if (mpz_sgn(ChildInfo(1, consVal)) == 0 && mpz_sgn(ChildInfo(2, consVal)) != 0) { // cond ? 0 : 1  = !cond
        ret->valStr = format("(!%s)", ChildInfo(0, valStr).c_str());
      } else Panic();
    } else if (ChildInfo(1, status) == VAL_CONSTANT && mpz_sgn(ChildInfo(1, consVal)) == 0) {
      ret->valStr = format("((!%s) & %s)", ChildInfo(0, valStr).c_str(), ChildInfo(2, valStr).c_str());
    } else if (ChildInfo(1, status) == VAL_CONSTANT && mpz_sgn(ChildInfo(1, consVal)) != 0) {
      ret->valStr = format("(%s | %s)", ChildInfo(0, valStr).c_str(), ChildInfo(2, valStr).c_str());
    } else if (ChildInfo(2, status) == VAL_CONSTANT && mpz_sgn(ChildInfo(2, consVal)) == 0) {
      ret->valStr = format("(%s & %s)", ChildInfo(0, valStr).c_str(), ChildInfo(1, valStr).c_str());
    } else if (ChildInfo(2, status) == VAL_CONSTANT && mpz_sgn(ChildInfo(2, consVal)) != 0) {
      ret->valStr = format("((!%s) | %s)", ChildInfo(0, valStr).c_str(), ChildInfo(1, valStr).c_str());
    } else {
      if (MUX_OPT) {
        ret->valStr = format("((%s & %s) | ((!%s) & %s))", ChildInfo(0, valStr).c_str(), ChildInfo(1, valStr).c_str(), ChildInfo(0, valStr).c_str(), ChildInfo(2, valStr).c_str());
      } else {
        std::string trueStr = ChildInfo(1, valStr);
        std::string falseStr = ChildInfo(2, valStr);
        if (ChildInfo(1, status) == VAL_CONSTANT) trueStr = format("%s%s", Cast(width, sign).c_str(), trueStr.c_str());
        if (ChildInfo(2, status) == VAL_CONSTANT) falseStr = format("%s%s", Cast(width, sign).c_str(), falseStr.c_str());
        ret->valStr = "(" + ChildInfo(0, valStr) + " ? " + trueStr + " : " + falseStr + ")";
      }
    }
  } else {
    if (MUX_OPT && ChildInfo(0, opNum) <= 1 && ChildInfo(1, opNum) <= 1  && ChildInfo(2, opNum) <= 1 && width <= BASIC_WIDTH) {
      ret->valStr = format("((-(%s)%s & %s) | ((-(%s)!%s) & %s))", widthUType(width).c_str(), ChildInfo(0, valStr).c_str(), ChildInfo(1, valStr).c_str(), widthUType(width).c_str(), ChildInfo(0, valStr).c_str(), ChildInfo(2, valStr).c_str());
    } else {
      std::string trueStr = ChildInfo(1, valStr);
      std::string falseStr = ChildInfo(2, valStr);
      if (ChildInfo(1, status) == VAL_CONSTANT) trueStr = format("%s%s", Cast(width, sign).c_str(), trueStr.c_str());
      if (ChildInfo(2, status) == VAL_CONSTANT) falseStr = format("%s%s", Cast(width, sign).c_str(), falseStr.c_str());
      ret->valStr = "(" + ChildInfo(0, valStr) + " ? " + trueStr + " : " + falseStr + ")";
    }
  }

  return ret;
}

std::string idx2Str(Node* node, int idx, int dim) {
  std::string ret;
  for (int i = node->dimension.size() - 1; i >= dim; i --) {
    ret = "[" + std::to_string(idx % node->dimension[i]) + "]" + ret;
    idx /= node->dimension[i];
  }
  return ret;
}

std::string setCons(std::string lvalue, int width, valInfo* info) {
  Assert(info->status == VAL_CONSTANT, "%s expect constant", lvalue.c_str());
  std::string ret;
  ret = format("%s = %s;\n", lvalue.c_str(), info->valStr.c_str());
  return ret;
}

valInfo* ENode::instsWhen(Node* node, std::string lvalue, bool isRoot) {
  /* cond is constant */
  if (getChild(0)->computeInfo->status == VAL_CONSTANT) {
    if (mpz_cmp_ui(ChildInfo(0, consVal), 0) == 0) {
      if (getChild(2)) computeInfo = Child(2, computeInfo);
      else computeInfo->status = VAL_EMPTY;
    }
    else {
      if (getChild(1)) computeInfo = Child(1, computeInfo);
      else computeInfo->status = VAL_EMPTY;
    }
    return computeInfo;
  }
  if (getChild(1) && ChildInfo(1, status) == VAL_CONSTANT && getChild(2) && ChildInfo(2, status) == VAL_CONSTANT) {
    if (ChildInfo(1, valStr) == ChildInfo(2, valStr)) {
      computeInfo = getChild(1)->computeInfo;
      return computeInfo;
    }
  }

  if (getChild(1) && ChildInfo(1, status) == VAL_INVALID && node->type == NODE_OTHERS) {
    if (getChild(2)) computeInfo = Child(2, computeInfo);
    else computeInfo->status = VAL_EMPTY;
    return computeInfo;
  }
  if (getChild(2) && ChildInfo(2, status) == VAL_INVALID && node->type == NODE_OTHERS) {
    if (getChild(1)) computeInfo = Child(1, computeInfo);
    else computeInfo->status = VAL_EMPTY;
    return computeInfo;
  }

  /* not constant */
  bool childBasic = (!getChild(1) || ChildInfo(1, width) <= BASIC_WIDTH) && (!getChild(2) || ChildInfo(2, width) <= BASIC_WIDTH);
  bool enodeBasic = node->width <= BASIC_WIDTH;
  valInfo* ret = computeInfo;

  if (childBasic && enodeBasic && getChild(1) && ChildInfo(1, opNum) >= 0 && (ChildInfo(1, status) == VAL_CONSTANT || ChildInfo(1, status) == VAL_VALID) &&
    getChild(2) && ChildInfo(2, opNum) >= 0 && (ChildInfo(2, status) == VAL_CONSTANT || ChildInfo(2, status) == VAL_VALID) && !isSubArray(lvalue, node))
      return instsMux(node, lvalue, isRoot);

  bool toMux = false;
  std::string condStr, trueStr, falseStr;
  auto assignment = [lvalue, node](bool isStmt, std::string expr, int width, bool sign, valInfo* info) {
    if (isStmt) return expr;
    if (expr.length() == 0 || expr == lvalue) return std::string("");
    else if (isSubArray(lvalue, node)) return arrayCopy(lvalue, node, info);
    else if (node->width < width) return format("%s = (%s & %s);", lvalue.c_str(), expr.c_str(), bitMask(node->width).c_str());
    else if (node->sign && node->width != width) return format("%s = %s%s;", lvalue.c_str(), Cast(width, sign).c_str(), expr.c_str());
    return lvalue + " = " + expr + ";";
  };
  if (!isSubArray(lvalue, node) && node->assignTree.size() == 1 && isRoot && node->width <= 128) {
    if (!getChild(1) && getChild(2) && ChildInfo(2, opNum) >= 0 && ChildInfo(2, opNum) < 1 && ChildInfo(2, status) != VAL_INVALID) {
      toMux = true;
      condStr = ChildInfo(0, valStr);
      trueStr = lvalue;
      falseStr = ChildInfo(2, valStr);
    } else if (!getChild(2) && getChild(1) && ChildInfo(1, opNum) >= 0 && ChildInfo(1, opNum) < 1 && ChildInfo(1, status) != VAL_INVALID) {
      toMux = true;
      condStr = ChildInfo(0, valStr);
      trueStr = ChildInfo(1, valStr);
      falseStr = lvalue;
    }
  }
  if (!toMux) {
    condStr = ChildInfo(0, valStr);
    trueStr = ((getChild(1) && ChildInfo(1, status) != VAL_INVALID) ?
                  assignment(ChildInfo(1, type) == TYPE_STMT, ChildInfo(1, valStr), ChildInfo(1, width), Child(1, sign), Child(1, computeInfo)) : "");
    falseStr = ((getChild(2) && ChildInfo(2, status) != VAL_INVALID) ? assignment(ChildInfo(2, type) == TYPE_STMT, ChildInfo(2, valStr), ChildInfo(2, width), Child(2, sign), Child(2, computeInfo)) : "");
  }

  if (toMux) {
    if (MUX_OPT && !sign) {
      if (width == 1) ret->valStr = format("((%s & %s) | ((!%s) & %s))", condStr.c_str(), trueStr.c_str(), condStr.c_str(), falseStr.c_str());
      else ret->valStr = format("((-(%s)%s & %s) | ((-(%s)!%s) & %s))", widthUType(width).c_str(), condStr.c_str(), trueStr.c_str(), widthUType(width).c_str(), condStr.c_str(), falseStr.c_str());
    } else {
      ret->valStr = format(" (%s ? %s : %s)", condStr.c_str(), trueStr.c_str(), falseStr.c_str());
    }
    ret->opNum = ChildInfo(0, opNum) + (getChild(1) ? ChildInfo(1, opNum) : 0) + (getChild(2) ? ChildInfo(2, opNum) : 0) + 1;
  } else {
    ret->valStr = format("if %s { %s } else { %s }", addBracket(condStr).c_str(), trueStr.c_str(), falseStr.c_str());
    ret->opNum = -1;
    ret->type = TYPE_STMT;
    ret->directUpdate = false;
  }

  /* update sameConstant and assignCons*/
  if ((!getChild(1) || ChildInfo(1, status) == VAL_EMPTY) && getChild(2)) {
    if (ChildInfo(2, sameConstant)) {
      ret->sameConstant = true;
      mpz_set(ret->assignmentCons, ChildInfo(2, assignmentCons));
    }
    if (isSubArray(lvalue, node)) {
      for (int i = ChildInfo(2, beg); i <= ChildInfo(2, end); i ++) {
        if (ChildInfo(2, getMemberInfo(i)) && ChildInfo(2, getMemberInfo(i))->status == VAL_CONSTANT) {
          valInfo* info = new valInfo();
          info->sameConstant = true;
          mpz_set(info->assignmentCons, ChildInfo(2, getMemberInfo(i))->consVal);
          ret->memberInfo.push_back(info);
        } else {
          ret->memberInfo.push_back(nullptr);
        }
      }
    }
  } else if (getChild(1) && (!getChild(2) || ChildInfo(2, status) == VAL_EMPTY)) {
    if (ChildInfo(1, sameConstant)) {
      ret->sameConstant = true;
      mpz_set(ret->assignmentCons, ChildInfo(1, assignmentCons));
    }
    if (isSubArray(lvalue, node) && node->type == NODE_REG_DST) {
      for (int i = ChildInfo(1, beg); i <= ChildInfo(1, end); i ++) {
        if (ChildInfo(1, getMemberInfo(i)) && ChildInfo(1, getMemberInfo(i))->status == VAL_CONSTANT) {
          valInfo* info = new valInfo();
          info->sameConstant = true;
          mpz_set(info->assignmentCons, ChildInfo(1, getMemberInfo(i))->consVal);
          ret->memberInfo.push_back(info);
        } else {
          ret->memberInfo.push_back(nullptr);
        }
      }
    }
  } else if (getChild(1) && getChild(2)) {
    if (ChildInfo(1, sameConstant) && ChildInfo(2, sameConstant) && (mpz_cmp(ChildInfo(1, assignmentCons), ChildInfo(2, assignmentCons)) == 0)) {
      ret->sameConstant = true;
      mpz_set(ret->assignmentCons, ChildInfo(1, assignmentCons));
    }
    if (isSubArray(lvalue, node) && node->type == NODE_REG_DST) {
      for (int i = ChildInfo(1, beg); i <= ChildInfo(1, end); i ++) {
        if (ChildInfo(1, getMemberInfo(i)) && ChildInfo(1, getMemberInfo(i))->status == VAL_CONSTANT &&
          ChildInfo(2, getMemberInfo(i)) && ChildInfo(2, getMemberInfo(i))->status == VAL_CONSTANT &&
          mpz_cmp(ChildInfo(1, getMemberInfo(i))->consVal, ChildInfo(2, getMemberInfo(i))->consVal) == 0){
            valInfo* info = new valInfo();
            info->sameConstant = true;
            mpz_set(info->assignmentCons, ChildInfo(1, getMemberInfo(i))->consVal);
            ret->memberInfo.push_back(info);
        } else {
          ret->memberInfo.push_back(nullptr);
        }
      }
    }
  }
  return ret;
}

valInfo* ENode::instsAdd(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;

  bool isConstant = (ChildInfo(0, status) == VAL_CONSTANT) && (ChildInfo(1, status) == VAL_CONSTANT);

  if (isConstant) {
    us_add(ret->consVal, ChildInfo(0, consVal), ChildInfo(0, width), ChildInfo(1, consVal), ChildInfo(1, width));
    ret->setConsStr();
  } else {
    std::string lstr = ChildInfo(0, valStr);
    std::string rstr = ChildInfo(1, valStr);
    int resWidth = width;
    bool signedOp = sign && ChildInfo(0, sign) && ChildInfo(1, sign);
    if (signedOp) { // signed extension
      int width = MAX(resWidth, MAX(ChildInfo(0, width), ChildInfo(1, width)));

      int lshiftBits = widthBits(width) - ChildInfo(0, width);
      if (lshiftBits == 0 || ChildInfo(0, status) == VAL_CONSTANT)
        lstr = format("%s%s%s", Cast(width, false).c_str(), Cast(ChildInfo(0, width), true).c_str(), lstr.c_str());
      else
        lstr = format("%s(%s(%s%s << %d) >> %d)", Cast(width, false).c_str(), Cast(width, true).c_str(), Cast(width, false).c_str(), lstr.c_str(), lshiftBits, lshiftBits);

      int rshiftBits = widthBits(width) - ChildInfo(1, width);
      if(rshiftBits == 0 || ChildInfo(1, status) == VAL_CONSTANT)
        rstr = format("%s%s%s", Cast(width, false).c_str(), Cast(ChildInfo(1, width), true).c_str(), rstr.c_str());
      else
        rstr = format("(%s(%s(%s%s << %d) >> %d))", Cast(width, false).c_str(), Cast(width, true).c_str(), Cast(width, false).c_str(), rstr.c_str(), rshiftBits, rshiftBits);
    }

    ret->opNum = ChildInfo(0, opNum) + ChildInfo(1, opNum) + 1;
    if (signedOp) {
      ret->valStr = "(" + lstr + " + " + rstr + ")";
    } else {
      ret->valStr = "(" + upperCast(width, ChildInfo(0, width), signedOp) + lstr + " + " + rstr + ")";
      if (width <= MAX(ChildInfo(0, width), ChildInfo(1, width))) {
        ret->valStr = format("(%s & %s)", ret->valStr.c_str(), bitMask(width).c_str());
      }
    }
  }
  return ret;
}

valInfo* ENode::instsSub(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;

  bool isConstant = (ChildInfo(0, status) == VAL_CONSTANT) && (ChildInfo(1, status) == VAL_CONSTANT);

  if (isConstant) {
    us_sub(ret->consVal, ChildInfo(0, consVal), ChildInfo(1, consVal), width);
    ret->setConsStr();
  } else {
    std::string lstr = ChildInfo(0, valStr);
    std::string rstr = ChildInfo(1, valStr);
    if (sign) {
      int width = MAX(ChildInfo(0, width), ChildInfo(1, width));
      int lshiftBits = widthBits(width) - ChildInfo(0, width);
      if (lshiftBits == 0 || ChildInfo(0, status) == VAL_CONSTANT)
        lstr = format("%s%s", Cast(ChildInfo(0, width), sign).c_str(), lstr.c_str());
      else
        lstr = format("(%s(%s%s << %d) >> %d)", Cast(width, true).c_str(), Cast(ChildInfo(0, width), false).c_str(), lstr.c_str(), lshiftBits, lshiftBits);
      int rshiftBits = widthBits(width) - ChildInfo(1, width);
      if (rshiftBits == 0 || ChildInfo(1, status) == VAL_CONSTANT)
        rstr = format("%s%s", Cast(ChildInfo(1, width), sign).c_str(), rstr.c_str());
      else
        rstr = format("(%s(%s%s << %d) >> %d)", Cast(width, true).c_str(), Cast(ChildInfo(1, width), false).c_str(), rstr.c_str(), rshiftBits, rshiftBits);
    }
    if (sign) {
      // FIRRTL subtraction wraps after narrowing; signed C++ overflow does not.
      int arithmeticWidth = MAX(width, MAX(ChildInfo(0, width), ChildInfo(1, width)));
      std::string cast = Cast(arithmeticWidth, false);
      std::string difference = "(" + cast + "(" + lstr + ") - " + cast + "(" + rstr + "))";
      int shift = widthBits(width) - width;
      ret->valStr = format("(%s(%s(%s)%s)%s)",
                          Cast(width, true).c_str(), Cast(width, false).c_str(),
                          difference.c_str(), shiftBits(shift, ShiftDir::Left).c_str(),
                          shiftBits(shift, ShiftDir::Right).c_str());
    } else {
      ret->valStr = "(" + upperCast(width, ChildInfo(0, width), false) + lstr + " - " + rstr + ")";
    }
    ret->opNum = ChildInfo(0, opNum) + ChildInfo(1, opNum) + 1;
    if (!sign) {
      ret->valStr = format("(%s & %s)", ret->valStr.c_str(), bitMask(width).c_str());
    }
  }
  return ret;
}

valInfo* ENode::instsMul(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;

  bool isConstant = (ChildInfo(0, status) == VAL_CONSTANT) && (ChildInfo(1, status) == VAL_CONSTANT);

  if (isConstant) {
    us_mul(ret->consVal, ChildInfo(0, consVal), ChildInfo(0, width), ChildInfo(1, consVal), ChildInfo(1, width));
    ret->setConsStr();
  } else {
    ret->valStr = "(" + upperCast(width, ChildInfo(0, width), sign)+ ChildInfo(0, valStr) + " * " + ChildInfo(1, valStr) + ")";
    ret->opNum = ChildInfo(0, opNum) + ChildInfo(1, opNum) + 1;
  }
  return ret;
}

valInfo* ENode::instsDIv(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;

  bool isConstant = (ChildInfo(0, status) == VAL_CONSTANT) && (ChildInfo(1, status) == VAL_CONSTANT);

  if (isConstant) {
    us_div(ret->consVal, ChildInfo(0, consVal), ChildInfo(0, width), ChildInfo(1, consVal), ChildInfo(1, width));
    ret->setConsStr();
  } else {
    ret->valStr = "gdiv(" + upperCast(width, ChildInfo(0, width), sign)+ ChildInfo(0, valStr) + ", " + ChildInfo(1, valStr) + ")";
    ret->opNum = ChildInfo(0, opNum) + ChildInfo(1, opNum) + 1;
  }
  return ret;
}

valInfo* ENode::instsRem(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;

  bool isConstant = (ChildInfo(0, status) == VAL_CONSTANT) && (ChildInfo(1, status) == VAL_CONSTANT);

  if (isConstant) {
    us_rem(ret->consVal, ChildInfo(0, consVal), ChildInfo(0, width), ChildInfo(1, consVal), ChildInfo(1, width));
    ret->setConsStr();
  } else {
    ret->valStr = "(" + upperCast(width, ChildInfo(0, width), sign)+ ChildInfo(0, valStr) + " % " + ChildInfo(1, valStr) + ")";
    ret->opNum = ChildInfo(0, opNum) + ChildInfo(1, opNum) + 1;
    if (sign) {
      // Any signed value rem -1 is zero, including the host MIN / -1 overflow.
      ret->valStr = format("((%s(%s) == -1) ? 0 : %s)",
                           Cast(ChildInfo(1, width), true).c_str(),
                           ChildInfo(1, valStr).c_str(), ret->valStr.c_str());
      ret->opNum++;
    }
  }
  return ret;
}

valInfo* ENode::instsLt(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;

  bool isConstant = (ChildInfo(0, status) == VAL_CONSTANT) && (ChildInfo(1, status) == VAL_CONSTANT);

  if (isConstant) {
    us_lt(ret->consVal, ChildInfo(0, consVal), ChildInfo(0, width), ChildInfo(1, consVal), ChildInfo(1, width));
    ret->setConsStr();
  } else if (ChildInfo(0, valStr) == ChildInfo(1, valStr)) {
    ret->setConstantByStr("0");
  } else {
    if (Child(0, sign)) {
      ret->valStr = format("(%s%s < %s%s)", Cast(Child(0, width), Child(0, sign)).c_str(), ChildInfo(0, valStr).c_str(),
                                            Cast(Child(1, width), Child(1, sign)).c_str(), ChildInfo(1, valStr).c_str());
    } else {
      ret->valStr = "(" + ChildInfo(0, valStr) + " < " + ChildInfo(1, valStr) + ")";
    }
    ret->opNum = ChildInfo(0, opNum) + ChildInfo(1, opNum) + 1;
  }
  return ret;
}

valInfo* ENode::instsLeq(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;

  bool isConstant = (ChildInfo(0, status) == VAL_CONSTANT) && (ChildInfo(1, status) == VAL_CONSTANT);

  if (isConstant) {
    us_leq(ret->consVal, ChildInfo(0, consVal), ChildInfo(0, width), ChildInfo(1, consVal), ChildInfo(1, width));
    ret->setConsStr();
  } else if (ChildInfo(0, valStr) == ChildInfo(1, valStr)) {
    ret->setConstantByStr("1");
  } else {
    if (Child(0, sign)) {
      ret->valStr = format("(%s%s <= %s%s)", Cast(Child(0, width), Child(0, sign)).c_str(), ChildInfo(0, valStr).c_str(),
                                            Cast(Child(1, width), Child(1, sign)).c_str(), ChildInfo(1, valStr).c_str());
    } else {
      ret->valStr = "(" + ChildInfo(0, valStr) + " <= " + ChildInfo(1, valStr) + ")";
    }
    ret->opNum = ChildInfo(0, opNum) + ChildInfo(1, opNum) + 1;
  }
  return ret;
}

valInfo* ENode::instsGt(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;

  bool isConstant = (ChildInfo(0, status) == VAL_CONSTANT) && (ChildInfo(1, status) == VAL_CONSTANT);

  if (isConstant) {
    us_gt(ret->consVal, ChildInfo(0, consVal), ChildInfo(0, width), ChildInfo(1, consVal), ChildInfo(1, width));
    ret->setConsStr();
  } else if (ChildInfo(0, valStr) == ChildInfo(1, valStr)) {
    ret->setConstantByStr("0");
  } else {
    if (Child(0, sign)) {
      ret->valStr = format("(%s%s > %s%s)", Cast(Child(0, width), Child(0, sign)).c_str(), ChildInfo(0, valStr).c_str(),
                                            Cast(Child(1, width), Child(1, sign)).c_str(), ChildInfo(1, valStr).c_str());
    } else {
      ret->valStr = "(" + ChildInfo(0, valStr) + " > " + ChildInfo(1, valStr) + ")";
    }
    ret->opNum = ChildInfo(0, opNum) + ChildInfo(1, opNum) + 1;
  }
  return ret;
}

valInfo* ENode::instsGeq(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;

  bool isConstant = (ChildInfo(0, status) == VAL_CONSTANT) && (ChildInfo(1, status) == VAL_CONSTANT);

  if (isConstant) {
    us_geq(ret->consVal, ChildInfo(0, consVal), ChildInfo(0, width), ChildInfo(1, consVal), ChildInfo(1, width));
    ret->setConsStr();
  } else if (ChildInfo(0, valStr) == ChildInfo(1, valStr)) {
    ret->setConstantByStr("1");
  } else {
    if (Child(0, sign)) {
      ret->valStr = format("(%s%s >= %s%s)", Cast(Child(0, width), Child(0, sign)).c_str(), ChildInfo(0, valStr).c_str(),
                                            Cast(Child(1, width), Child(1, sign)).c_str(), ChildInfo(1, valStr).c_str());
    } else {
      ret->valStr = "(" + ChildInfo(0, valStr) + " >= " + ChildInfo(1, valStr) + ")";
    }
    ret->opNum = ChildInfo(0, opNum) + ChildInfo(1, opNum) + 1;
  }
  return ret;
}

valInfo* ENode::instsEq(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;

  bool isConstant = (ChildInfo(0, status) == VAL_CONSTANT) && (ChildInfo(1, status) == VAL_CONSTANT);

  if (isConstant) {
    us_eq(ret->consVal, ChildInfo(0, consVal), ChildInfo(0, width), ChildInfo(1, consVal), ChildInfo(1, width));
    ret->setConsStr();
  } else if (ChildInfo(0, valStr) == ChildInfo(1, valStr)) {
    ret->setConstantByStr("1");
  } else if ((ChildInfo(0, status) == VAL_CONSTANT && mpzOutOfBound(ChildInfo(0, consVal), Child(1, width)))
      ||(ChildInfo(1, status) == VAL_CONSTANT && mpzOutOfBound(ChildInfo(1, consVal), Child(0, width)))) {
    ret->setConstantByStr("0");
  } else {
    if (Child(1, width) == 1 && ChildInfo(0, status) == VAL_CONSTANT && mpz_cmp_ui(ChildInfo(0, consVal), 1) == 0) {
      computeInfo = Child(1, computeInfo);
    } else if (Child(0, width) == 1 && ChildInfo(1, status) == VAL_CONSTANT && mpz_cmp_ui(ChildInfo(1, consVal), 1) == 0) {
      computeInfo = Child(0, computeInfo);
    } else if (Child(0, sign)) {
      ret->valStr = format("(%s%s == %s%s)", (ChildInfo(0, status) == VAL_CONSTANT ? "" : Cast(ChildInfo(0, width), ChildInfo(0, sign)).c_str()), ChildInfo(0, valStr).c_str(),
                                             (ChildInfo(1, status) == VAL_CONSTANT ? "" : Cast(ChildInfo(1, width), ChildInfo(1, sign)).c_str()), ChildInfo(1, valStr).c_str());
    } else {
      ret->valStr = "(" + ChildInfo(0, valStr) + " == " + ChildInfo(1, valStr) + ")";
      ret->opNum = ChildInfo(0, opNum) + ChildInfo(1, opNum) + 1;
    }
  }
  return ret;
}

valInfo* ENode::instsNeq(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;

  bool isConstant = (ChildInfo(0, status) == VAL_CONSTANT) && (ChildInfo(1, status) == VAL_CONSTANT);

  if (isConstant) {
    us_neq(ret->consVal, ChildInfo(0, consVal), ChildInfo(0, width), ChildInfo(1, consVal), ChildInfo(1, width));
    ret->setConsStr();
  } else if (ChildInfo(0, valStr) == ChildInfo(1, valStr)) {
    ret->setConstantByStr("0");
  } else {
    if (Child(1, width) == 1 && ChildInfo(0, status) == VAL_CONSTANT && mpz_sgn(ChildInfo(0, consVal)) == 0) {
      computeInfo = Child(1, computeInfo);
    } else if (Child(0, width) == 1 && ChildInfo(1, status) == VAL_CONSTANT && mpz_sgn(ChildInfo(1, consVal)) == 0) {
      computeInfo = Child(0, computeInfo);
    } else if (Child(0, sign)) {
      ret->valStr = format("(%s%s != %s%s)", (ChildInfo(0, status) == VAL_CONSTANT ? "" : Cast(ChildInfo(0, width), ChildInfo(0, sign)).c_str()), ChildInfo(0, valStr).c_str(),
                                             (ChildInfo(1, status) == VAL_CONSTANT ? "" : Cast(ChildInfo(1, width), ChildInfo(1, sign)).c_str()), ChildInfo(1, valStr).c_str());
    } else {
      if (ChildInfo(0, typeWidth) >= ChildInfo(1, typeWidth) && ChildInfo(0, status) != VAL_CONSTANT)
        ret->valStr = "(" + ChildInfo(0, valStr) + " != " + ChildInfo(1, valStr) + ")";
      else
        ret->valStr = format("(%s != %s)", ChildInfo(1, valStr).c_str(), ChildInfo(0, valStr).c_str());
      ret->opNum = ChildInfo(0, opNum) + ChildInfo(1, opNum) + 1;
    }
  }
  return ret;
}

valInfo* ENode::instsDshl(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;

  bool isConstant = (ChildInfo(0, status) == VAL_CONSTANT) && (ChildInfo(1, status) == VAL_CONSTANT);

  if (isConstant) {
    if (sign) TODO();
    u_dshl(ret->consVal, ChildInfo(0, consVal), ChildInfo(0, width), ChildInfo(1, consVal), ChildInfo(1, width));
    ret->setConsStr();
  } else {
    int castWidth = MAX(width, (1 << ChildInfo(1, width)) + 1);
    ret->valStr = format("(%s(%s%s%s) & %s)", Cast(width, sign).c_str(),
                                upperCast(castWidth, ChildInfo(0, width), sign).c_str(),
                                ChildInfo(0, valStr).c_str(),
                                shiftBits(ChildInfo(1, valStr), ShiftDir::Left).c_str(),
                                bitMask(width).c_str());
    ret->opNum = ChildInfo(0, opNum) + ChildInfo(1, opNum) + 1;
  }
  return ret;
}

valInfo* ENode::instsDshr(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;

  bool isConstant = (ChildInfo(0, status) == VAL_CONSTANT) && (ChildInfo(1, status) == VAL_CONSTANT);

  if (isConstant) {
    (sign ? s_dshr : u_dshr)(ret->consVal, ChildInfo(0, consVal), ChildInfo(0, width), ChildInfo(1, consVal), ChildInfo(1, width));
    ret->setConsStr();
  } else if (ChildInfo(1, status) == VAL_CONSTANT && mpz_sgn(ChildInfo(1, consVal)) == 0) {
    if (width == ChildInfo(0, width)) {
      ret->valStr = ChildInfo(0, valStr);
      ret->opNum = ChildInfo(0, opNum);
    } else {
      ret->valStr = format("(%s & %s)", ChildInfo(0, valStr).c_str(), bitMask(width).c_str());
      ret->opNum = ChildInfo(0, opNum) + 1;
    }
  } else {
    const std::string value = format("%s%s",
                                     Cast(ChildInfo(0, width), Child(0, sign)).c_str(),
                                     ChildInfo(0, valStr).c_str());
    const std::string shifted = format("((%s %s) & %s)", value.c_str(),
                                       shiftBits(ChildInfo(1, valStr), ShiftDir::Right).c_str(),
                                       bitMask(width).c_str());
    const int shiftWidth = ChildInfo(1, width);
    const bool mayOvershift = shiftWidth >= 63 ||
      (uint64_t{1} << shiftWidth) > static_cast<uint64_t>(ChildInfo(0, width));
    if (mayOvershift) {
      const std::string overshift = Child(0, sign)
        ? format("((%s < 0) ? %s : 0)", value.c_str(), bitMask(width).c_str())
        : "0";
      ret->valStr = format("((%s >= %d) ? %s : %s)",
                           ChildInfo(1, valStr).c_str(), ChildInfo(0, width),
                           overshift.c_str(), shifted.c_str());
    } else {
      ret->valStr = shifted;
    }
    ret->opNum = ChildInfo(0, opNum) + ChildInfo(1, opNum) + 1;
  }
  if (ChildInfo(0, typeWidth) > BASIC_WIDTH) {
    ret->typeWidth = ChildInfo(0, typeWidth);
  }
  return ret;
}

valInfo* ENode::instsAnd(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;

  bool isConstant = (ChildInfo(0, status) == VAL_CONSTANT) && (ChildInfo(1, status) == VAL_CONSTANT);

  if (isConstant) {
    if (sign) TODO();
    u_and(ret->consVal, ChildInfo(0, consVal), ChildInfo(0, width), ChildInfo(1, consVal), ChildInfo(1, width));
    ret->setConsStr();
  } else if ((ChildInfo(0, status) == VAL_CONSTANT && mpz_sgn(ChildInfo(0, consVal)) == 0) ||
            (ChildInfo(1, status) == VAL_CONSTANT && mpz_sgn(ChildInfo(1, consVal)) == 0)) {
          ret->setConstantByStr("0");
  } else if (ChildInfo(0, status) == VAL_CONSTANT && ChildInfo(0, width) == ChildInfo(1, width) && allOnes(ChildInfo(0, consVal), width)) {
    computeInfo = Child(1, computeInfo);
  } else if (ChildInfo(1, status) == VAL_CONSTANT && ChildInfo(0, width) == ChildInfo(1, width) && allOnes(ChildInfo(1, consVal), width)) {
    computeInfo = Child(0, computeInfo);
  } else {
    std::string lhs = upperCast(width, ChildInfo(0, width), Child(0, sign)) + ChildInfo(0, valStr);
    std::string rhs = upperCast(width, ChildInfo(1, width), Child(1, sign)) + ChildInfo(1, valStr);
    ret->valStr = "(" + lhs + " & " + rhs + ")";
    ret->opNum = ChildInfo(0, opNum) + ChildInfo(1, opNum) + 1;
  }
  if (ChildInfo(0, typeWidth) > BASIC_WIDTH || ChildInfo(1, typeWidth) > BASIC_WIDTH) {
    ret->typeWidth = MAX(ChildInfo(0, typeWidth), ChildInfo(1, typeWidth));
  }
  return ret;
}

valInfo* ENode::instsOr(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;

  bool isConstant = (ChildInfo(0, status) == VAL_CONSTANT) && (ChildInfo(1, status) == VAL_CONSTANT);

  if (isConstant) {
    if (sign) TODO();
    u_ior(ret->consVal, ChildInfo(0, consVal), ChildInfo(0, width), ChildInfo(1, consVal), ChildInfo(1, width));
    ret->setConsStr();
  } else if (ChildInfo(0, status) == VAL_CONSTANT && mpz_sgn(ChildInfo(0, consVal)) == 0) {
    ret->valStr = ChildInfo(1, valStr);
    ret->opNum = ChildInfo(1, opNum);
  } else if (ChildInfo(1, status) == VAL_CONSTANT && mpz_sgn(ChildInfo(1, consVal)) == 0) {
    ret->valStr = ChildInfo(0, valStr);
    ret->opNum = ChildInfo(0, opNum);
  } else {
    std::string lhs = upperCast(width, ChildInfo(0, width), Child(0, sign)) + ChildInfo(0, valStr);
    std::string rhs = upperCast(width, ChildInfo(1, width), Child(1, sign)) + ChildInfo(1, valStr);
    ret->valStr = "(" + lhs + " | " + rhs + ")";
    ret->opNum = ChildInfo(0, opNum) + ChildInfo(1, opNum) + 1;
  }
  if (ChildInfo(0, typeWidth) > BASIC_WIDTH || ChildInfo(1, typeWidth) > BASIC_WIDTH) {
    ret->typeWidth = MAX(ChildInfo(0, typeWidth), ChildInfo(1, typeWidth));
  }
  return ret;
}

valInfo* ENode::instsXor(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;

  bool isConstant = (ChildInfo(0, status) == VAL_CONSTANT) && (ChildInfo(1, status) == VAL_CONSTANT);

  if (isConstant) {
    if (sign) TODO();
    u_xor(ret->consVal, ChildInfo(0, consVal), ChildInfo(0, width), ChildInfo(1, consVal), ChildInfo(1, width));
    ret->setConsStr();
  } else {
    std::string lhs = upperCast(width, ChildInfo(0, width), Child(0, sign)) + ChildInfo(0, valStr);
    std::string rhs = upperCast(width, ChildInfo(1, width), Child(1, sign)) + ChildInfo(1, valStr);
    ret->valStr = "(" + lhs + " ^ " + rhs + ")";
    ret->opNum = ChildInfo(0, opNum) + ChildInfo(1, opNum) + 1;
  }
  if (ChildInfo(0, typeWidth) > BASIC_WIDTH || ChildInfo(1, typeWidth) > BASIC_WIDTH) {
    ret->typeWidth = MAX(ChildInfo(0, typeWidth), ChildInfo(1, typeWidth));
  }
  return ret;
}

valInfo* ENode::instsCat(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;

  bool isConstant = (ChildInfo(0, status) == VAL_CONSTANT) && (ChildInfo(1, status) == VAL_CONSTANT);

  if (ChildInfo(0, status) == VAL_CONSTANT) {
    for (valInfo* info : Child(1, computeInfo)->memberInfo) {
      if (info && info->status == VAL_CONSTANT) {
        valInfo* newMemberInfo = new valInfo(width, sign);
        newMemberInfo->status = VAL_CONSTANT;
        u_cat(newMemberInfo->consVal, ChildInfo(0, consVal), ChildInfo(0, width), info->consVal, info->width);
        newMemberInfo->setConsStr();
        ret->memberInfo.push_back(newMemberInfo);
      } else {
        ret->memberInfo.push_back(nullptr);
      }
    }
  }

  if (isConstant) {
    if (sign) TODO();
    u_cat(ret->consVal, ChildInfo(0, consVal), ChildInfo(0, width), ChildInfo(1, consVal), ChildInfo(1, width));
    ret->setConsStr();
  } else {
    std::string hi;
    if (ChildInfo(0, status) == VAL_CONSTANT) {
      mpz_t cons_hi;
      mpz_init(cons_hi);
      u_shl(cons_hi, ChildInfo(0, consVal), ChildInfo(0, width), ChildInfo(1, width));
      if (Child(0, sign)) TODO();
      if (mpz_sgn(cons_hi)) hi = getConsStr(cons_hi);
    } else
      hi = "(" + upperCast(width, ChildInfo(0, width), false) + ChildInfo(0, valStr) + shiftBits(Child(1, width), ShiftDir::Left) + ")";
    if (hi.length() == 0) { // hi is zero
      ret->valStr = upperCast(width, ChildInfo(1, width), ChildInfo(1, sign)) + ChildInfo(1, valStr);
      ret->opNum = ChildInfo(1, opNum) + 1;
    } else {
      if (ChildInfo(1, status) == VAL_CONSTANT && mpz_sgn(ChildInfo(1, consVal)) == 0) {
        ret->valStr = hi;
      } else {
        ret->valStr = format("(%s | %s%s)", hi.c_str(), Cast(Child(1, width), false).c_str(), ChildInfo(1, valStr).c_str());
      }
      ret->opNum = ChildInfo(0, opNum) + ChildInfo(1, opNum) + 1;
    }
  }
  return ret;
}

valInfo* ENode::instsAsUInt(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;

  bool isConstant = ChildInfo(0, status) == VAL_CONSTANT;

  if (isConstant) {
    if (sign) TODO();
    u_asUInt(ret->consVal, ChildInfo(0, consVal), ChildInfo(0, width));
    ret->setConsStr();
  } else {
    ret->valStr = "(" + Cast(width, false) + ChildInfo(0, valStr) + " & " + bitMask(Child(0, width)) + ")";
    ret->opNum = ChildInfo(0, opNum) + 1;
  }
  return ret;
}

valInfo* ENode::instsAsSInt(Node* node, std::string lvalue, bool isRoot) {
  // Aggregate connects are converted element by element in arrayCopy.
  if (ChildInfo(0, type) == TYPE_ARRAY) return computeInfo = Child(0, computeInfo);
  valInfo* ret = computeInfo;

  bool isConstant = ChildInfo(0, status) == VAL_CONSTANT;

  if (isConstant) {
    if (!sign) TODO();
    s_asSInt(ret->consVal, ChildInfo(0, consVal), ChildInfo(0, width));
    ret->setConsStr();
  } else {
    if (Child(0, sign)) ret->valStr = format("%s%s%s", Cast(width, true).c_str(), Cast(ChildInfo(0, width), true).c_str(), ChildInfo(0, valStr).c_str());
    else {
      int shift = widthBits(width) - ChildInfo(0, width);
      if (shift == 0)
        ret->valStr = format("(%s%s)", Cast(width, true).c_str(), ChildInfo(0, valStr).c_str(), shift, shift);
      else
        ret->valStr = format("(%s(%s%s %s) %s)",
                             Cast(width, true).c_str(),
                             Cast(width, false).c_str(),
                             ChildInfo(0, valStr).c_str(),
                             shiftBits(shift, ShiftDir::Left).c_str(),
                             shiftBits(shift, ShiftDir::Right).c_str());
    }
    ret->opNum = ChildInfo(0, opNum) + 1;
  }
  return ret;
}

valInfo* ENode::instsAsClock(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;

  bool isConstant = ChildInfo(0, status) == VAL_CONSTANT;

  if (isConstant) {
    if (sign) TODO();
    u_asClock(ret->consVal, ChildInfo(0, consVal), ChildInfo(0, width));
    ret->setConsStr();
  } else {
    ret->valStr = "(" + ChildInfo(0, valStr) + " != 0)";
    ret->opNum = ChildInfo(0, opNum) + 1;
  }
  return ret;
}

valInfo* ENode::instsAsAsyncReset(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;

  bool isConstant = ChildInfo(0, status) == VAL_CONSTANT;

  if (isConstant) {
    if (sign) TODO();
    u_asAsyncReset(ret->consVal, ChildInfo(0, consVal), ChildInfo(0, width));
    ret->setConsStr();
  } else {
    if (ChildInfo(0, width) == 1) ret->valStr = ChildInfo(0, valStr);
    else ret->valStr = "(" + ChildInfo(0, valStr) + " != 0)";
    ret->opNum = ChildInfo(0, opNum) + 1;
  }
  return ret;
}

valInfo* ENode::instsCvt(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;

  bool isConstant = ChildInfo(0, status) == VAL_CONSTANT;

  if (isConstant) {
    (sign ? s_cvt : u_cvt)(ret->consVal, ChildInfo(0, consVal), ChildInfo(0, width));
    ret->setConsStr();
  } else {
    ret->valStr = "(" + Cast(width, sign) + ChildInfo(0, valStr) + ")";
    ret->opNum = ChildInfo(0, opNum) + 1; // may keep same ?
  }
  return ret;
}

valInfo* ENode::instsNeg(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;

  bool isConstant = ChildInfo(0, status) == VAL_CONSTANT;

  if (isConstant) {
    if (!sign) TODO();
    s_neg(ret->consVal, ChildInfo(0, consVal), ChildInfo(0, width));
    ret->setConsStr();
  } else {
    /* cast explicitly only if type do not match or argument is UInt */
    std::string castStr = (typeCmp(width, ChildInfo(0, width)) > 0 || !getChild(0)->sign) ? Cast(width, sign) : "";
    ret->valStr = "(-" + castStr + ChildInfo(0, valStr) + ")";
    ret->opNum = ChildInfo(0, opNum) + 1;
  }
  return ret;
}

valInfo* ENode::instsNot(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;

  bool isConstant = ChildInfo(0, status) == VAL_CONSTANT;
  if (Child(0, width) != ChildInfo(0, width)) TODO();
  if (isConstant) {
    if (sign) TODO();
    u_not(ret->consVal, ChildInfo(0, consVal), ChildInfo(0, width));
    ret->setConsStr();
  } else {
    ret->valStr = "(" + ChildInfo(0, valStr) + " ^ " + bitMask(width) + ")";
    ret->opNum = ChildInfo(0, opNum) + 1;
  }
  return ret;
}

valInfo* ENode::instsAndr(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;

  bool isConstant = ChildInfo(0, status) == VAL_CONSTANT;
  if (Child(0, width) != ChildInfo(0, width)) TODO();
  if (isConstant) {
    if (sign) TODO();
    u_andr(ret->consVal, ChildInfo(0, consVal), ChildInfo(0, width));
    ret->setConsStr();
  } else {
    ret->valStr = "(" + ChildInfo(0, valStr) + " == " + bitMask(ChildInfo(0, width)) + ")";
    ret->opNum = ChildInfo(0, opNum) + 1;
  }
  return ret;
}

valInfo* ENode::instsOrr(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;

  bool isConstant = ChildInfo(0, status) == VAL_CONSTANT;
  if (Child(0, width) != ChildInfo(0, width)) TODO();
  if (isConstant) {
    if (sign) TODO();
    u_orr(ret->consVal, ChildInfo(0, consVal), ChildInfo(0, width));
    ret->setConsStr();
  } else{
    ret->valStr = "(" + ChildInfo(0, valStr) + " != 0 )";
    ret->opNum = ChildInfo(0, opNum) + 1;
  }
  return ret;
}

valInfo* ENode::instsXorr(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;

  bool isConstant = ChildInfo(0, status) == VAL_CONSTANT;

  if (isConstant) {
    if (sign) TODO();
    u_xorr(ret->consVal, ChildInfo(0, consVal), ChildInfo(0, width));
    ret->setConsStr();
  } else {
    ret->opNum = ChildInfo(0, opNum) + 1;
    int width = Child(0, width);
    const char *val = ChildInfo(0, valStr).c_str();
    if (width > 256) TODO();
    ret->valStr = format("(__builtin_parityl(%s)", val);
    if (Child(0, width) > 64)  ret->valStr += format(" ^ __builtin_parityl(%s >> 64)", val);
    if (Child(0, width) > 128) ret->valStr += format(" ^ __builtin_parityl(%s >> 128)", val);
    if (Child(0, width) > 192) ret->valStr += format(" ^ __builtin_parityl(%s >> 192)", val);
    ret->valStr += ")";
  }
  return ret;
}

valInfo* ENode::instsPad(Node* node, std::string lvalue, bool isRoot) {
  // Preserve each member's source width until arrayCopy emits its conversion.
  if (ChildInfo(0, type) == TYPE_ARRAY) return computeInfo = Child(0, computeInfo);
  /* no operation for UInt variable */
  if (!sign || (width <= ChildInfo(0, width))) {
    if (ChildInfo(0, opNum) >= 0 && (int)widthBits(ChildInfo(0, width)) < width) {
      computeInfo->valStr = format("((%s)%s)", widthUType(width).c_str(), ChildInfo(0, valStr).c_str());
      computeInfo->opNum = ChildInfo(0, opNum) + 1;
    } else {
      computeInfo->valStr = ChildInfo(0, valStr);
      computeInfo->opNum = ChildInfo(0, opNum);
    }
    return computeInfo;
  }
  /* SInt padding */
  valInfo* ret = computeInfo;

  bool isConstant = ChildInfo(0, status) == VAL_CONSTANT;

  if (isConstant) {
    (sign ? s_pad : u_pad)(ret->consVal, ChildInfo(0, consVal), ChildInfo(0, width), values[0]);  // n(values[0]) == width
    ret->setConsStr();
  } else {
    if (width > BASIC_WIDTH) TODO();
    int shift = widthBits(width) - ChildInfo(0, width);
    std::string lshiftVal = "(" + Cast(width, true) + ChildInfo(0, valStr) + shiftBits(shift, ShiftDir::Left) + ")";
    std::string signExtended = "(" + lshiftVal + shiftBits(shift, ShiftDir::Right) + ")";
    ret->valStr = "(" + signExtended + " & " + bitMask(width) + ")";
    ret->opNum = ChildInfo(0, opNum) + 1;
  }
  return ret;
}

valInfo* ENode::instsShl(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;

  bool isConstant = ChildInfo(0, status) == VAL_CONSTANT;
  int n = values[0];

  if (isConstant) {
    if (sign) TODO();
    u_shl(ret->consVal, ChildInfo(0, consVal), ChildInfo(0, width), n);
    ret->setConsStr();
  } else {
    ret->valStr = "(" + upperCast(width, ChildInfo(0, width), sign) + ChildInfo(0, valStr) + shiftBits(n, ShiftDir::Left)+ ")";
    ret->opNum = ChildInfo(0, opNum) + 1;
  }
  return ret;
}

valInfo* ENode::instsShr(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;

  bool isConstant = ChildInfo(0, status) == VAL_CONSTANT;
  int n = values[0];

  if (isConstant) {
    (sign ? s_shr : u_shr)(ret->consVal, ChildInfo(0, consVal), ChildInfo(0, width), values[0]);  // n(values[0]) == width
    ret->setConsStr();
  } else {
    ret->valStr = "(" + ChildInfo(0, valStr) + shiftBits(n, ShiftDir::Right) + ")";
    ret->opNum = ChildInfo(0, opNum) + 1;
  }
  if (ChildInfo(0, typeWidth) > BASIC_WIDTH) {
    ret->typeWidth = ChildInfo(0, typeWidth);
  }
  return ret;
}
/*
  trancate the n least significant bits
  different from tail operantion defined in firrtl spec (changed in inferWidth)
*/
valInfo* ENode::instsHead(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;

  bool isConstant = ChildInfo(0, status) == VAL_CONSTANT;
  int n = values[0];
  Assert(n >= 0, "child width %d is less than current width %d", Child(0, width), values[0]);

  if (isConstant) {
    if (sign) TODO();
    u_head(ret->consVal, ChildInfo(0, consVal), ChildInfo(0, width), n);
    ret->setConsStr();
  } else {
    if (Child(0, sign)) {
      ret->valStr = "(" + Cast(ChildInfo(0, width), sign) + ChildInfo(0, valStr) + shiftBits(n, ShiftDir::Right) + ")";
    }  else {
      ret->valStr = "(" + ChildInfo(0, valStr) + shiftBits(n, ShiftDir::Right) + ")";
    }
    ret->opNum = ChildInfo(0, opNum) + 1;
  }
  return ret;
}

/*
  remain the n least significant bits
  different from tail operantion defined in firrtl spec (changed in inferWidth)
*/
valInfo* ENode::instsTail(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;

  bool isConstant = ChildInfo(0, status) == VAL_CONSTANT;
  int n = MIN(width, values[0]);

  if (isConstant) {
    if (sign) TODO();
    u_tail(ret->consVal, ChildInfo(0, consVal), ChildInfo(0, width), n); // u_tail remains the last n bits
    ret->setConsStr();
  } else {
    if (Child(0, sign)) {
      ret->valStr = "(" + Cast(width, sign) + ChildInfo(0, valStr) + " & " + bitMask(n) + ")";
    }  else {
      ret->valStr = "(" + ChildInfo(0, valStr) + " & " + bitMask(n) + ")";
    }
    ret->opNum = ChildInfo(0, opNum) + 1;
  }
  return ret;
}

void infoBits(valInfo* ret, ENode* enode, valInfo* childInfo) {
  bool isConstant = childInfo->status == VAL_CONSTANT;

  int hi = enode->values[0];
  int lo = enode->values[1];
  int w = hi - lo + 1;

  // bits() returns UInt. Even a full logical-width slice needs a mask when
  // signed native storage contains sign-extension bits above that width.

  if (isConstant) {
    if (enode->sign) TODO();
    u_bits(ret->consVal, childInfo->consVal, childInfo->width, hi, lo);
    ret->setConsStr();
  } else if (lo >= childInfo->width) {
    ret->setConstantByStr("0");
  } else if (!childInfo->sign && childInfo->width <= BASIC_WIDTH && lo == 0 && w == childInfo->width) {
    ret->valStr = childInfo->valStr;
    ret->opNum = childInfo->opNum;
  } else {
    std::string shift;
    if (lo == 0) {
      if (childInfo->sign) shift = Cast(childInfo->width, childInfo->sign) + childInfo->valStr;
      else shift = childInfo->valStr;
    } else {
      if (childInfo->sign) shift = "(" + Cast(childInfo->width, childInfo->sign) + childInfo->valStr + shiftBits(lo, ShiftDir::Right) + ")";
      else shift = "(" + childInfo->valStr + shiftBits(lo, ShiftDir::Right) + ")";
    }
    ret->valStr = "(" + shift + " & " + bitMask(w) + ")";
    ret->opNum = childInfo->opNum + 1;
  }
}

valInfo* ENode::instsBits(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;

  bool isConstant = ChildInfo(0, status) == VAL_CONSTANT;
  
  int hi = values[0];
  int lo = values[1];
  int w = hi - lo + 1;

  if (isConstant) {
    if (sign) TODO();
    u_bits(ret->consVal, ChildInfo(0, consVal), ChildInfo(0, width), hi, lo);
    ret->setConsStr();
  } else if (lo >= Child(0, width) || lo >= ChildInfo(0, width)) {
    ret->setConstantByStr("0");
  } else if (!ChildInfo(0, sign) && ChildInfo(0, width) <= BASIC_WIDTH && lo == 0 && w == ChildInfo(0, width)) {
    ret->valStr = ChildInfo(0, valStr);
    ret->opNum = ChildInfo(0, opNum);
  } else {
    infoBits(ret, this, Child(0, computeInfo));
    for (valInfo* info : ChildInfo(0, memberInfo)) {
      if (info) {
        valInfo* memInfo = info->dup();
        memInfo->width = ret->width;
        memInfo->sign = ret->sign;
        memInfo->typeWidth = upperPower2(ret->width);
        infoBits(memInfo, this, info);
        ret->memberInfo.push_back(memInfo);
      } else {
        ret->memberInfo.push_back(nullptr);
      }
    }
  }
  return ret;
}

valInfo* ENode::instsBitsNoShift(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;

  bool isConstant = ChildInfo(0, status) == VAL_CONSTANT;

  int hi = values[0];
  int lo = values[1];
  int w = hi + 1;

  if (isConstant) {
    if (sign) TODO();
    u_bits_noshift(ret->consVal, ChildInfo(0, consVal), ChildInfo(0, width), hi, lo);
    ret->setConsStr();
  } else if (lo >= Child(0, width) || lo >= ChildInfo(0, width)) {
    ret->setConstantByStr("0");
  } else if (!ChildInfo(0, sign) && ChildInfo(0, width) <= BASIC_WIDTH && lo == 0 && w == ChildInfo(0, width)) {
    ret->valStr = ChildInfo(0, valStr);
    ret->opNum = ChildInfo(0, opNum);
  } else {
    ret->valStr = "(" + ChildInfo(0, valStr) + " & " + rangeMask(hi, lo) + ")";
    ret->opNum = ChildInfo(0, opNum) + 1;
  }
  return ret;
}

valInfo* ENode::instsIndexInt(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;

  Assert(width <= BASIC_WIDTH, "index width %d > BASIC_WIDTH", width);
  ret->opNum = 0;
  ret->valStr = "[" + std::to_string(values[0]) + "]";
  return ret;
}

valInfo* ENode::instsIndex(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;
  
  Assert(width <= BASIC_WIDTH, "index width %d > BASIC_WIDTH", width);
  ret->opNum = ChildInfo(0, opNum);
  ret->valStr = "[" + ChildInfo(0, valStr) + "]";
  return ret;
}

valInfo* ENode::instsInt(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;
  std::string str;
  int base;
  std::tie(base, str) = firStrBase(strVal);
  ret->setConstantByStr(str, base);
  ret->opNum = 0;
  bool needSigned = sign || (!str.empty() && str[0] == '-');
  if (needSigned) {
    // A negative literal must be interpreted as signed even if the sign bit
    // was lost earlier; otherwise two's-complement masks like -2 will be
    // zero-extended and mis-evaluated.
    sign = true;
    ret->sign = true;
    s_asSInt(ret->consVal, ret->consVal, width);
    ret->setConsStr();
  }
  return ret;
}

valInfo* ENode::instsGroup(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;
  ret->opNum = 0;
  std::string str = format("(%s[]){", widthUType(node->width).c_str());
  for (size_t i = 0; i < getChildNum(); i ++) {
    if (i != 0) str += ", ";
    str += ChildInfo(i, valStr);
    ret->opNum = MAX(ret->opNum, ChildInfo(i, opNum));
    ret->memberInfo.push_back(Child(i, computeInfo));
  }
  str += "}";
  ret->valStr = str;
  ret->type = TYPE_ARRAY;
  return ret;
}

valInfo* ENode::instsReadMem(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;
  Assert(node->type == NODE_READER || node->type == NODE_READWRITER, "invalid type %d", node->type);
  Node* memory = memoryNode;
  ret->valStr = memory->name + "[" + ChildInfo(0, valStr) + "]";
  for (size_t i = 0; i < memory->dimension.size(); i ++) {
    computeInfo->valStr += "[i" + std::to_string(i) + "]";
  }

  if (memory->width > width) {
    ret->valStr = format("(%s & %s)", ret->valStr.c_str(), bitMask(width).c_str());
  }
  ret->opNum = 0;
  return ret;
}

valInfo* ENode::instsWriteMem(Node* node, std::string lvalue, bool isRoot) {
  valInfo* ret = computeInfo;
  Assert(node->type == NODE_WRITER || node->type == NODE_READWRITER, "invalid type %d", node->type);
  Node* memory = memoryNode;

  std::string indexStr;
  if (node->isArray()) {
    Assert(lvalue.compare(0, node->name.length(), node->name) == 0, "writer lvalue %s does not start with %s", lvalue.c_str(), node->name.c_str());
    indexStr = lvalue.substr(node->name.length());
  }
  if (isSubArray(lvalue, node)) {
    std::string arraylvalue = format("%s[%s]%s", memory->name.c_str(), ChildInfo(0, valStr).c_str(), indexStr.c_str());
    ret->valStr = arrayCopy(arraylvalue, node, Child(1, computeInfo), countArrayIndex(arraylvalue) - 1);
  } else {
    if (memory->width < width) {
      ret->valStr = format("%s[%s]%s = %s & %s;", memory->name.c_str(), ChildInfo(0, valStr).c_str(), indexStr.c_str(), ChildInfo(1, valStr).c_str(), bitMask(memory->width).c_str());
    } else {
      ret->valStr = format("%s[%s]%s = %s;", memory->name.c_str(), ChildInfo(0, valStr).c_str(), indexStr.c_str(), ChildInfo(1, valStr).c_str());
    }
  }
  ret->opNum = -1;
  ret->type = TYPE_STMT;
  return ret;
}

valInfo* ENode::instsInvalid(Node* node, std::string lvalue, bool isRoot) {
  computeInfo->status = VAL_INVALID;
  return computeInfo;
}

valInfo* ENode::instsPrintf() {
  valInfo* ret = computeInfo;
  ret->status = VAL_VALID;
  std::string printfInst = format("gprintf(%s", strVal.c_str());
  for (size_t i = 0; i < getChildNum(); i ++) {
    int argBits = ChildInfo(i, typeWidth);
    printfInst += ", " + std::to_string(argBits);
    if (argBits <= 32) {
      printfInst += ", (uint32_t)(" + ChildInfo(i, valStr) + ")";
    } else if (argBits <= 64) {
      printfInst += ", (uint64_t)(" + ChildInfo(i, valStr) + ")";
    } else {
      printfInst += ", " + ChildInfo(i, valStr);
    }
  }
  printfInst += ");";

  ret->valStr = printfInst;
  ret->opNum = -1;
  return ret;
}

valInfo* ENode::instsExit() {
  valInfo* ret = computeInfo;
  ret->status = VAL_FINISH;
  std::string exitInst = format("if %s { exit(%s); }", addBracket(ChildInfo(0, valStr)).c_str(), strVal.c_str());
  ret->valStr = exitInst;
  ret->opNum = -1;
  return ret;
}

valInfo* ENode::instsAssert() {
  valInfo* ret = computeInfo;
  ret->status = VAL_FINISH;
  std::string predStr = ChildInfo(0, valStr);
  std::string enStr = ChildInfo(1, valStr);
  std::string assertInst;

  if ((ChildInfo(1, status) == VAL_CONSTANT && mpz_cmp_ui(ChildInfo(1, consVal), 0) == 0) ||
      (ChildInfo(0, status) == VAL_CONSTANT && mpz_cmp_ui(ChildInfo(0, consVal), 0) != 0)) {
    assertInst = "";
  } else if (ChildInfo(1, status) == VAL_CONSTANT) { // en is constant non-zero
    assertInst = "gAssert(" + predStr + ", " + strVal;
  } else if (ChildInfo(0, status) == VAL_CONSTANT) { // pred is constant 0, en is not constant
    assertInst = "gAssert(!" + enStr + ", " + strVal;
  } else {
    // A guarded assertion conceptually checks `if (!(!en || pred))`.
    // With logical `||` (or even `i1` bitwise `|`), the compiler typically lowers
    // this into two short-circuit branches. Because `en` (e.g., handshake valid)
    // can toggle dynamically across cycles, the first short-circuit branch is
    // often taken and hard to predict, consuming BTB entries and causing
    // mispredictions even though assertions almost never fail.
    //
    // Since both `en` and `pred` are strictly 1-bit unsigned values ({0, 1}),
    // `(!en || pred)` is equivalent to `(en <= pred)`:
    //   (0 <= 0) -> true,  (0 <= 1) -> true,
    //   (1 <= 1) -> true,  (1 <= 0) -> false (the only failure case).
    // This folds the check into a single `cmp + ja` pair, eliminating the
    // short-circuit branch and leaving only one strictly never-taken branch
    // in normal execution.
    assertInst = "gAssert((" + enStr + ") <= (" + predStr + "), " + strVal;
    //assertInst = "gAssert(!" + enStr + " || " + predStr + ", " + strVal;
  }
  
  if (!assertInst.empty()) {
    for (size_t i = 2; i < getChildNum(); i++) {
      int argBits = ChildInfo(i, width);
      assertInst += ", " + std::to_string(argBits);
      if (argBits <= 32) {
        assertInst += ", (uint32_t)(" + ChildInfo(i, valStr) + ")";
      } else if (argBits <= 64) {
        assertInst += ", (uint64_t)(" + ChildInfo(i, valStr) + ")";
      } else {
        assertInst += ", " + ChildInfo(i, valStr);
      }
    }
    assertInst += ");";
  }
  ret->valStr = assertInst;
  ret->opNum = -1;
  return ret;
}

valInfo* ENode::instsReset(Node* node, std::string lvalue, bool isRoot) {
  Assert(node->type == NODE_REG_SRC, "node %s is not reg_src\n", node->name.c_str());

  if (ChildInfo(0, status) == VAL_CONSTANT) {
    if (mpz_sgn(ChildInfo(0, consVal)) == 0) {
      computeInfo->status = VAL_EMPTY;
      return computeInfo;
    } else {
      computeInfo = Child(1, computeInfo);
    }
    return computeInfo;
  }

  valInfo* resetVal = Child(1, computeInfo);
  std::string ret;
  if (node->isArray() && isSubArray(lvalue, node)) {
      ret = arrayCopy(lvalue, node, resetVal);
  } else {
    ret = format("%s = %s;", lvalue.c_str(), resetVal->valStr.c_str());
  }
  computeInfo->valStr = format("if %s { %s }", addBracket(ChildInfo(0, valStr)).c_str(), ret.c_str());
  computeInfo->opNum = -1;
  computeInfo->type = TYPE_STMT;
  computeInfo->sameConstant = resetVal->sameConstant;
  mpz_set(computeInfo->assignmentCons, resetVal->consVal);
  return computeInfo;
}

valInfo* ENode::instsExtFunc(Node* n) {
  valInfo* ret = computeInfo;
  ret->status = VAL_FINISH;
  std::string extInst = n->name + "(";
  for (size_t i = 0; i < getChildNum(); i ++) {
    if (i != 0) extInst += ", ";
    extInst += ChildInfo(i, valStr);
  }
  ret->valStr = extInst;
  return ret;
}

valInfo* allocNodeInfo(Node* n) {
  valInfo* ret = new valInfo();
  ret->width = n->width;
  ret->sign = n->sign;
  ret->valStr = n->name;
  ret->typeWidth = upperPower2(n->width);
  return ret;
}

/* compute enode */
valInfo* ENode::compute(Node* n, std::string lvalue, bool isRoot, bool isLvalue) {
  if (computeInfo) return computeInfo;
  if (width == 0 && !IS_INVALID_LVALUE(lvalue)) {
    computeInfo = new valInfo();
    computeInfo->setConstantByStr("0");
    return computeInfo;
  }
  for (ENode* childNode : child) {
    if (childNode) childNode->compute(n, lvalue, false);
  }
  if (nodePtr) {
    if (nodePtr->isArray()) {
      computeInfo = allocNodeInfo(nodePtr);
      std::string boundsCheck;
      const bool isPartialRef = getChildNum() < nodePtr->dimension.size();
      for (size_t i = 0; i < child.size(); i++) {
        ENode* childENode = child[i];
        if (childENode->opType == OP_INDEX) {
          const std::string& index = childENode->getChild(0)->computeInfo->valStr;
          const int indexWidth = childENode->getChild(0)->computeInfo->width;
          const bool mayBeOutOfBounds = indexWidth >= 63 ||
            (uint64_t{1} << indexWidth) > static_cast<uint64_t>(nodePtr->dimension[i]);
          if (mayBeOutOfBounds) {
            if (!boundsCheck.empty()) boundsCheck += " && ";
            boundsCheck += format("(%s < %d)", index.c_str(), nodePtr->dimension[i]);
          }
          if (mayBeOutOfBounds && !isLvalue && isPartialRef) {
            computeInfo->valStr += format("[((%s < %d) ? %s : 0)]",
                                          index.c_str(), nodePtr->dimension[i], index.c_str());
            continue;
          }
        }
        computeInfo->valStr += childENode->computeInfo->valStr;
      }
      if (!boundsCheck.empty()) {
        computeInfo->boundsCheck = boundsCheck;
        if (!isLvalue && getChildNum() == nodePtr->dimension.size()) {
          computeInfo->valStr = format("((%s) ? %s : 0)",
                                       boundsCheck.c_str(), computeInfo->valStr.c_str());
        }
      }
      int beg, end;
      std::tie(beg, end) = getIdx(nodePtr);
      computeInfo->beg = beg;
      computeInfo->end = end;
      if (!IS_INVALID_LVALUE(lvalue) && computeInfo->status == VAL_VALID) {
        size_t refLen = computeInfo->valStr.length();
        size_t loopDim = nodePtr->dimension.size() - getChildNum();
        for (size_t i = 0; i < loopDim; i ++) {
          computeInfo->valStr += "[i" + std::to_string(i) + "]";
        }
        /* One loop dimension walks the innermost, contiguous elements. Every
           operator builds a valInfo of its own, so only a bare reference is
           ever recorded. */
        if (loopDim == 1) computeInfo->arrayRefLen = refLen;
      }
    } else {
      computeInfo = allocNodeInfo(nodePtr);
      if (child.size() != 0) {
        valInfo* indexInfo = computeInfo->dup();
        computeInfo = indexInfo;
        for (ENode* childENode : child)
          computeInfo->valStr += childENode->computeInfo->valStr;
      }
    }

    if (getChildNum() < nodePtr->dimension.size()) {
      // Keep the actual source element width until arrayCopy emits each
      // conversion. Changing only the metadata silently drops narrowing and
      // can incorrectly make a width-changing array copy eligible for memcpy.
    } else if (!IS_INVALID_LVALUE(lvalue) && computeInfo->width <= BASIC_WIDTH) {
      if (computeInfo->width > width) {
        if (computeInfo->status == VAL_CONSTANT) {
          computeInfo->width = width;
          computeInfo->updateConsVal();
        }
        else {
          computeInfo->valStr = format("(%s & %s)", computeInfo->valStr.c_str(), bitMask(width).c_str());
          computeInfo->width = width;
        }
      }
      if (computeInfo->status == VAL_CONSTANT) ;
      else if (sign && computeInfo->width < width && computeInfo->status == VAL_VALID) { // sign extend
        if (width > BASIC_WIDTH) TODO();
        int extendedWidth = widthBits(width);
        int shift = extendedWidth - computeInfo->width;
        if (extendedWidth != width)
          computeInfo->valStr = format("((%s(%s%s %s) %s) & %s)",
                                          Cast(width, true).c_str(),
                                          Cast(computeInfo->width, false).c_str(),
                                          computeInfo->valStr.c_str(),
                                          shiftBits(shift, ShiftDir::Left).c_str(),
                                          shiftBits(shift, ShiftDir::Right).c_str(), bitMask(width).c_str());
        else
          computeInfo->valStr = format("(%s(%s%s %s) %s)",
                                       Cast(width, true).c_str(),
                                       Cast(computeInfo->width, false).c_str(),
                                       computeInfo->valStr.c_str(),
                                       shiftBits(shift, ShiftDir::Left).c_str(),
                                       shiftBits(shift, ShiftDir::Right).c_str());
        computeInfo->opNum = 1;
        computeInfo->width = width;
      } else if (sign && nodePtr->nodeIsRoot && computeInfo->width < (int)widthBits(width)) {
        int shift = widthBits(width) - computeInfo->width;
        computeInfo->valStr = format("(%s(%s%s %s) %s)",
                                    Cast(width, true).c_str(),
                                    Cast(computeInfo->width, false).c_str(),
                                    computeInfo->valStr.c_str(),
                                    shiftBits(shift, ShiftDir::Left).c_str(),
                                    shiftBits(shift, ShiftDir::Right).c_str());
      } else if (sign) {
        computeInfo->valStr = format("(%s%s)", Cast(width, true).c_str(), computeInfo->valStr.c_str());
      }
    } else if (!IS_INVALID_LVALUE(lvalue)) { // info->width > BASIC_WIDTH
      if (computeInfo->width > width) {
        if (computeInfo->status == VAL_CONSTANT) {
          computeInfo->width = width;
          computeInfo->updateConsVal();
        }
        else {
          computeInfo->valStr = format("(%s & %s)", computeInfo->valStr.c_str(), bitMask(width).c_str());
          computeInfo->width = width;
        }
      }
      computeInfo->opNum = 1;
    }

    MUX_DEBUG(printf("  %p(node) width %d info->width %d status %d val %s sameConstant %d opNum %d instsNum %ld %p\n", this, width, computeInfo->width, computeInfo->status, computeInfo->valStr.c_str(), computeInfo->sameConstant, computeInfo->opNum, computeInfo->insts.size(), computeInfo));
    for (size_t i = 0; i < computeInfo->memberInfo.size(); i ++) {
      if (computeInfo->memberInfo[i]) {
        MUX_DEBUG(printf("idx %ld %s instNum %ld %p\n", i, computeInfo->memberInfo[i]->valStr.c_str(), computeInfo->memberInfo[i]->insts.size(), computeInfo->memberInfo[i]));
      }
    }
    return computeInfo;
  }

  valInfo* ret = new valInfo(width, sign);
  computeInfo = ret;
  switch(opType) {
    case OP_ADD: instsAdd(n, lvalue, isRoot); break;
    case OP_SUB: instsSub(n, lvalue, isRoot); break;
    case OP_MUL: instsMul(n, lvalue, isRoot); break;
    case OP_DIV: instsDIv(n, lvalue, isRoot); break;
    case OP_REM: instsRem(n, lvalue, isRoot); break;
    case OP_LT:  instsLt(n, lvalue, isRoot); break;
    case OP_LEQ: instsLeq(n, lvalue, isRoot); break;
    case OP_GT:  instsGt(n, lvalue, isRoot); break;
    case OP_GEQ: instsGeq(n, lvalue, isRoot); break;
    case OP_EQ:  instsEq(n, lvalue, isRoot); break;
    case OP_NEQ: instsNeq(n, lvalue, isRoot); break;
    case OP_DSHL: instsDshl(n, lvalue, isRoot); break;
    case OP_DSHR: instsDshr(n, lvalue, isRoot); break;
    case OP_AND: instsAnd(n, lvalue, isRoot); break;
    case OP_OR:  instsOr(n, lvalue, isRoot); break;
    case OP_XOR: instsXor(n, lvalue, isRoot); break;
    case OP_CAT: instsCat(n, lvalue, isRoot); break;
    case OP_ASUINT: instsAsUInt(n, lvalue, isRoot); break;
    case OP_SEXT:
    case OP_ASSINT: instsAsSInt(n, lvalue, isRoot); break;
    case OP_ASCLOCK: instsAsClock(n, lvalue, isRoot); break;
    case OP_ASASYNCRESET: instsAsAsyncReset(n, lvalue, isRoot); break;
    case OP_CVT: instsCvt(n, lvalue, isRoot); break;
    case OP_NEG: instsNeg(n, lvalue, isRoot); break;
    case OP_NOT: instsNot(n, lvalue, isRoot); break;
    case OP_ANDR: instsAndr(n, lvalue, isRoot); break;
    case OP_ORR: instsOrr(n, lvalue, isRoot); break;
    case OP_XORR: instsXorr(n, lvalue, isRoot); break;
    case OP_PAD: instsPad(n, lvalue, isRoot); break;
    case OP_SHL: instsShl(n, lvalue, isRoot); break;
    case OP_SHR: instsShr(n, lvalue, isRoot); break;
    case OP_HEAD: instsHead(n, lvalue, isRoot); break;
    case OP_TAIL: instsTail(n, lvalue, isRoot); break;
    case OP_BITS: instsBits(n, lvalue, isRoot); break;
    case OP_BITS_NOSHIFT: instsBitsNoShift(n, lvalue, isRoot); break;
    case OP_INDEX_INT: instsIndexInt(n, lvalue, isRoot); break;
    case OP_INDEX: instsIndex(n, lvalue, isRoot); break;
    case OP_MUX: instsMux(n, lvalue, isRoot); break;
    case OP_WHEN: instsWhen(n, lvalue, isRoot); break;
    case OP_INT: instsInt(n, lvalue, isRoot); break;
    case OP_READ_MEM: instsReadMem(n, lvalue, isRoot); break;
    case OP_WRITE_MEM: instsWriteMem(n, lvalue, isRoot); break;
    case OP_INVALID: instsInvalid(n, lvalue, isRoot); break;
    case OP_RESET: instsReset(n, lvalue, isRoot); break;
    case OP_GROUP: instsGroup(n, lvalue, isRoot); break;
    case OP_PRINTF: instsPrintf(); break;
    case OP_ASSERT: instsAssert(); break;
    // case OP_EXT_FUNC: instsExtFunc(n); break;
    case OP_EXIT: instsExit(); break;
    default:
      Assert(0, "invalid opType %d\n", opType);
      Panic();
  }
  MUX_DEBUG(printf("  %p %s op %d width %d val %s status %d sameConstant %d instsNum %ld opNum %d %p\n", this, n ? n->name.c_str() : "null", opType, width, computeInfo->valStr.c_str(), computeInfo->status, computeInfo->sameConstant, computeInfo->insts.size(), computeInfo->opNum, computeInfo));
  return computeInfo;

}

void extractCommonInstInfo(std::set<InstInfo>& s1, std::set<InstInfo>& s2, std::set<InstInfo>& common) {
  std::set_intersection(
      s1.begin(), s1.end(),
      s2.begin(), s2.end(),
      std::inserter(common, common.end())
  );

  std::set<InstInfo> s1_unique;
  std::set_difference(
      s1.begin(), s1.end(),
      common.begin(), common.end(),
      std::inserter(s1_unique, s1_unique.end())
  );

  std::set<InstInfo> s2_unique;
  std::set_difference(
      s2.begin(), s2.end(),
      common.begin(), common.end(),
      std::inserter(s2_unique, s2_unique.end())
  );

  s1.swap(s1_unique);
  s2.swap(s2_unique);
}
void StmtNode::compute(std::vector<InstInfo>& insts, std::set<InstInfo> assign_insts[]) {
  switch (type) {
    case OP_STMT_SEQ: {
      if (assign_insts != nullptr) {
        for (StmtNode* stmt : child) {
          stmt->compute(insts, assign_insts);
        }
      } else {
        std::set<InstInfo> assign[2]; // Collector for all the SUPER_INFO_ASSIGN_{BEG/END}
        const auto marker = insts.size() > 0 ? insts.size() - 1 : 0;
        for (StmtNode* stmt : child) {
          stmt->compute(insts, assign);
        }
        insts.insert(insts.begin() + static_cast<std::ptrdiff_t>(marker), assign[0].begin(), assign[0].end());
        insts.insert(insts.end(), assign[1].begin(), assign[1].end());
      }
    }
      break;
    case OP_STMT_WHEN: {
      Assert(getChild(0)->isENode, "invalid when condition\n");
      Assert(assign_insts != nullptr, "a when that is not in seq");
      std::set<InstInfo> insts_branch_if_assign[2],insts_branch_else_assign[2]; // Collector for the SUPER_INFO_ASSIGN_{BEG/END} in if and else branch

      std::vector<InstInfo> branch_if_insts, branch_else_insts;
      valInfo* cond = getChild(0)->enode->compute(nullptr, INVALID_LVALUE, false);
      getChild(1)->compute(branch_if_insts, insts_branch_if_assign);
      getChild(2)->compute(branch_else_insts, insts_branch_else_assign);

      extractCommonInstInfo(insts_branch_if_assign[0], insts_branch_else_assign[0], assign_insts[0]);
      extractCommonInstInfo(insts_branch_if_assign[1], insts_branch_else_assign[1], assign_insts[1]);

      insts.emplace_back(format("if %s {", addBracket(cond->valStr).c_str()), SUPER_INFO_IF);
      insts.reserve(insts.size()
              + insts_branch_if_assign[0].size() * 2
              + branch_if_insts.size()
              + insts_branch_else_assign[0].size() * 2
              + branch_else_insts.size()
              + 3); // "if {", "} else {", "}"
      insts.insert(insts.end(), insts_branch_if_assign[0].begin(), insts_branch_if_assign[0].end());
      insts.insert(insts.end(), std::make_move_iterator(branch_if_insts.begin()), std::make_move_iterator(branch_if_insts.end()));
      insts.insert(insts.end(), insts_branch_if_assign[1].begin(), insts_branch_if_assign[1].end());
      /* Don't emit empty else block */
      if (!getChild(2)->child.empty()) {
        insts.emplace_back("} else {", SUPER_INFO_ELSE);
        insts.insert(insts.end(), insts_branch_else_assign[0].begin(), insts_branch_else_assign[0].end());
        insts.insert(insts.end(), std::make_move_iterator(branch_else_insts.begin()), std::make_move_iterator(branch_else_insts.end()));
        insts.insert(insts.end(), insts_branch_else_assign[1].begin(), insts_branch_else_assign[1].end());
      }
      insts.emplace_back("}", SUPER_INFO_DEDENT); // if block
      break;
    }
    case OP_STMT_NODE: {
      Assert(!isENode, "invalid stmt node\n");
      Node* node = tree->getlval()->getNode();
      valInfo* linfo = tree->getlval()->compute(node, INVALID_LVALUE, false, true);
      valInfo* rinfo = tree->getRoot()->compute(node, linfo->valStr, true);
      if (!linfo->boundsCheck.empty()) {
        insts.emplace_back(format("if (%s) {", linfo->boundsCheck.c_str()), SUPER_INFO_IF);
      }
      if (rinfo->status == VAL_FINISH || node->type == NODE_SPECIAL) { // printf / assert
        insts.emplace_back(rinfo->valStr);
      } else if (rinfo->status == VAL_INVALID) {
      } else if (rinfo->opNum >= 0) {
        if (rinfo->valStr != linfo->valStr) {
          if (belong){
            if (assign_insts) assign_insts[0].emplace(SUPER_INFO_ASSIGN_BEG, belong);
            else insts.emplace_back(SUPER_INFO_ASSIGN_BEG, belong);
          }
          if (isSubArray(linfo->valStr, node)) {
            insts.emplace_back(arrayCopy(linfo->valStr, node, rinfo));
          } else {
            insts.emplace_back(format("%s = %s;", linfo->valStr.c_str(), rinfo->valStr.c_str()));
          }
          if (belong) {
            if (assign_insts) assign_insts[1].emplace(SUPER_INFO_ASSIGN_END, belong);
            else insts.emplace_back(SUPER_INFO_ASSIGN_END, belong);
          }
        }
      } else {
        if (belong) {
          if (assign_insts) assign_insts[0].emplace(SUPER_INFO_ASSIGN_BEG, belong);
          else insts.emplace_back(SUPER_INFO_ASSIGN_BEG, belong);
        }
        insts.emplace_back(rinfo->valStr);
        if (belong) {
          if (assign_insts) assign_insts[1].emplace(SUPER_INFO_ASSIGN_END, belong);
          else insts.emplace_back(SUPER_INFO_ASSIGN_END, belong);
        }
      }
      if (!linfo->boundsCheck.empty()) {
        insts.emplace_back("}", SUPER_INFO_DEDENT);
      }
      break;
    }
    default: Panic();
  }
}

void StmtTree::compute(std::vector<InstInfo>& insts) {
  root->compute(insts);
}

void ExpTree::clearInfo(){
  std::stack<ENode*> s;
  s.push(getRoot());
  s.push(getlval());

  while(!s.empty()) {
    ENode* top = s.top();
    s.pop();
    if (!top) continue;
    top->computeInfo = nullptr;
    for (ENode* child : top->child) s.push(child);
  }
}

void Node::updateIsRoot() {
  if (anyExtEdge() || next.size() != 1 || isReset() || isExt()) nodeIsRoot = true;
  for (Node* prevNode : prev) {
    if (prevNode->type == NODE_REG_SRC && !prevNode->regSplit && prevNode->getDst()->super == super) {
      nodeIsRoot = true;
    }
  }
}

std::string computeExtMod(SuperNode* super) {
  Assert(super->member[0]->type == NODE_EXT && super->member[0]->assignTree.size() == 1, "invalid extmod\n");

  std::string funcName = (super->member[0]->extraInfo.length() ? super->member[0]->extraInfo : super->member[0]->name);

  std::string funcDecl = "void " + funcName + "(";
  std::string inst = funcName + "(";
  int argIdx = 0;
  for (auto param : super->member[0]->params) {
    funcDecl += (param.first ? "int _" : "const char* _") + std::to_string(argIdx ++) + ", ";
    inst += param.second + ", ";
  }

  for (size_t i = 0; i < super->member[0]->member.size(); i ++) {
    Node* arg = super->member[0]->member[i];
    if (i != 0) {
      funcDecl += ", ";
      inst += ", ";
    }

    if (arg->type == NODE_EXT_IN) {
      if (arg->isArray()) {
        for (size_t j = 0; j < arg->arrayEntryNum(); j ++) {
          if (j != 0) {
            funcDecl += ", ";
            inst += ", ";
          }
          if (arg->status == CONSTANT_NODE) {
            inst += arg->computeInfo->valStr;
          } else {
            inst += arg->name + "[" + std::to_string(j) + "]";
          }
          funcDecl += widthUType(arg->width) + " _" + std::to_string(argIdx ++);
        }
      } else {
        funcDecl += widthUType(arg->width) + " _" + std::to_string(argIdx ++);
        if (arg->status == CONSTANT_NODE) inst += arg->computeInfo->valStr;
        else inst += arg->name;
      }
    } else {
      if (arg->isArray()) {
        TODO();
      } else {
        funcDecl += widthUType(arg->width) + "& _" + std::to_string(argIdx ++);
        inst += arg->name;
      }
    }
  }
  funcDecl += ");";
  inst += ");";
  super->insts.push_back(inst);
  return funcDecl;
}

void graph::instsGenerator() {
  maxConcatNum = 0;
  std::set<Node*> s;
  std::set<Node*> s_array;
  for (SuperNode* super : sortedSuper) {
    for (Node* n : super->member) n->updateIsRoot();
  }
  for (SuperNode* super : sortedSuper) {
    if (super->superType == SUPER_EXTMOD) {
      extDecl.push_back(computeExtMod(super));
    } else {
      super->stmtTree->compute(super->insts);
    }
  }
  for (SuperNode* super : allReset) {
    super->stmtTree->compute(super->insts);
  }

  /* remove constant nodes */
  size_t totalNodes = countNodes();
  size_t totalSuper = sortedSuper.size();
  /* TODO: remove constant nodes */

  size_t optimizeNodes = countNodes();
  size_t optimizeSuper = sortedSuper.size();
  printf("[instGenerator] remove %ld constantNodes (%ld -> %ld)\n", totalNodes - optimizeNodes, totalNodes, optimizeNodes);
  printf("[instGenerator] remove %ld superNodes (%ld -> %ld)\n",  totalSuper - optimizeSuper, totalSuper, optimizeSuper);

}
