/**
 * @file PNode.h
 * @brief Declaration of PNode and PList classes.
 */

#ifndef PNODE_H
#define PNODE_H

#include <cstdint>
#include <deque>
#include <initializer_list>
#include <memory>

/**
 * @class PList
 * @brief A class representing a list of PNodes.
 *
 */
class PList;
class Node;

/* AST Node */
enum PNodeType{
  P_EMPTY,
  P_CIRCUIT,
  P_MOD,
  P_EXTMOD,
  P_INTMOD,
  P_PORTS,
  P_INPUT,
  P_OUTPUT,
  P_WIRE_DEF,
  P_REG_DEF,
  P_REG_RESET_DEF,
  P_INST,
  P_NODE,
  P_CONNECT,
  P_PAR_CONNECT,
  P_WHEN,
  P_SEQ_MEMORY,
  P_COMB_MEMORY,
  P_WRITE,
  P_READ,
  P_INFER,
  P_MPORT,
  P_READER,
  P_WRITER,
  P_READWRITER,
  P_RUW,
  P_RLATENCT,
  P_WLATENCT,
  P_DATATYPE,
  P_DEPTH,
  P_REF,
  P_REF_DOT,
  P_REF_IDX_INT,
  P_REF_IDX_EXPR,
  P_2EXPR,
  P_1EXPR,
  P_1EXPR1INT,
  P_1EXPR2INT,
  P_FIELD,
  P_FLIP_FIELD,
  P_AG_ARRAY,
  P_AG_FIELDS,
  P_Clock,
  P_ASYRESET,
  P_RESET,
  P_INT_TYPE,
  P_PROBE,
  P_EXPR_INT_NOINIT,
  P_EXPR_INT_INIT,
  P_EXPR_MUX,
  P_STATEMENTS,
  P_PRINTF,
  P_EXPRS,
  P_ASSERT,
  P_STOP, // exit
  P_INDEX,
  P_CONS_INDEX,
  P_L_CONS_INDEX,
  P_L_INDEX,
  P_INVALID,
  P_PARAM_STR,
  P_PARAM_INT,
  P_PARAMS
};

class AggrType;

/**
 * @class PNode
 * @brief A class representing a node in a parse tree.
 *
 */
class PNode {
 public:
  // At least as of FIRRTL 6, a PNode holds at most 2 extraInfo entries
  // (used by primop_1expr2int for hi/lo). Increase this limit directly if more are needed.
  static constexpr uint8_t MAX_EXTRA_INFO = 2;

  /**
   * @brief Default constructor.
   */
  PNode() {}

  /**
   * @brief Constructor with a type parameter.
   *
   * @param _type The type of the node.
   */
  PNode(PNodeType _type, int _lineno = -1) : type(_type), lineno(_lineno) {}

  /**
   * @brief Constructor with a string parameter.
   *
   * @param str The string value of the node.
   */
  PNode(const char* str, int _lineno = -1) : name(str ? str : ""), lineno(_lineno) {}

  static void* operator new(size_t) = delete;
  static void* operator new[](size_t) = delete;

  /**
   * @brief A vector of child nodes.
   */
  std::vector<PNode*> child;
  const char* info = "";
  const char* name = "";
  const char* extraInfo[MAX_EXTRA_INFO] = {nullptr, nullptr};
  PNodeType type = P_EMPTY;
  int width = 0;
  int lineno = -1;
  uint8_t extraCount = 0;
  bool sign = false;

  void appendChild(PNode* p);
  void appendExtraInfo(const char* info);
  void appendChildList(PList* plist);
  void setWidth(int _width);
  int getChildNum();
  PNode* getChild(int idx);
  int getExtraNum() const { return extraCount; }
  const char* getExtra(int idx) const;
  void setSign(bool s) { sign = s; }
};

/**
 * @class PList
 * @brief A class representing pnode list in a parse tree.
 *
 */
class PList {
 public:
  /**
   * @brief Constructor with a initial node parameter.
   *
   * @param pnode
   */
  PList(PNode* pnode) { siblings.push_back(pnode); }
  PList() {}

  static void* operator new(size_t) = delete;
  static void* operator new[](size_t) = delete;

  std::vector<PNode*> siblings;

  void append(PNode* pnode);
  void concat(PList* plist);
};

class ParseArena {
  struct CharBlock {
    std::unique_ptr<char[]> data;
    size_t used = 0;
    size_t cap = 0;
  };
  static constexpr size_t INITIAL_CHAR_BLOCK = 64 * 1024;    // 64 KiB
  static constexpr size_t MAX_CHAR_BLOCK     = 1024 * 1024;  // 1 MiB

  std::vector<CharBlock> strBlocks;
  std::deque<PNode> nodes;
  std::deque<PList> lists;

 public:
  ParseArena() = default;
  ParseArena(const ParseArena&) = delete;
  ParseArena& operator=(const ParseArena&) = delete;
  ParseArena(ParseArena&&) = default;
  ParseArena& operator=(ParseArena&&) = default;

  const char* dupStr(const char* s, size_t len);
  const char* dupStr(const char* s);

  PNode* newPNode(PNodeType type, int lineno = -1);
  PNode* newPNode(PNodeType type, int lineno, const char* name,
                  std::initializer_list<PNode*> children = {});
  PNode* newPNodeWithInfo(PNodeType type, int lineno, const char* info, const char* name,
                          std::initializer_list<PNode*> children = {});
  PList* newPList();
  PList* newPList(PNode* first);
};

struct ParsedAST {
  PNode* root = nullptr;
  std::vector<ParseArena> arenas;

  void clear() {
    root = nullptr;
    arenas.clear();
  }
};

#endif
