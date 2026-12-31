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
  // Root of a circuit,
  //  name: Name of top module
  //  child: All modules of this circuit
  P_CIRCUIT,
  // A module,
  //  name: Identifier of module
  //  child0: P_PORTS, port node of this module
  //  child1: P_STATEMENTS
  P_MOD,
  // An external, implemented DIP-C alike
  // function call
  // name: Name
  // child0: P_PORTS,
  // child1: P_PARAMS
  // extraInfo: String, will become function name
  P_EXTMOD,
  P_INTMOD,
  // Ports of a module
  //  child: P_INPUTs and P_OUTPUTs
  P_PORTS,
  // Input or Output port for Module/ExtModule
  // name: Name
  // child0: type
  P_INPUT,
  P_OUTPUT,
  // Define a wire
  //  name: Identifier of wire
  //  child: type of the wire
  P_WIRE_DEF,
  // Register without reset
  //  name: Identifier of reg
  //  child0: type of the reg
  //  child1: P_REF, clock
  P_REG_DEF,
  // Register with reset
  //  name: Identifier of reg
  //  child0: type of the reg
  //  child1: P_REF, clock
  //  child2: P_REF, reset
  //  child3: reset value
  P_REG_RESET_DEF,
  // Instance of a module
  //  name: name of the instance
  //  extraInfo: string, name of the module
  P_INST,
  P_NODE,
  // Connection
  //  child0: LVal: ref
  //  child1: RVal: expr
  P_CONNECT,
  // Partial connect, removed in FIRRTL 2.0.0
  P_PAR_CONNECT,
  P_WHEN,
  P_SEQ_MEMORY,
  // CHIRRTL CMem
  //  child0: P_DATATYPE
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
  // Wrapper of a type, for CHIRRTL MEM
  //  child0: the type
  P_DATATYPE,
  P_DEPTH,
  // Reference of a node
  //  child0: the node
  P_REF,
  P_REF_DOT,
  P_REF_IDX_INT,
  P_REF_IDX_EXPR,
  P_2EXPR,
  P_CAT,
  P_1EXPR,
  P_1EXPR1INT,
  P_1EXPR2INT,
  // Field of an aggregate
  //  child: type
  P_FIELD,
  // Like P_FIELD but flipped
  P_FLIP_FIELD,
  // An array
  //  child: type
  //  extraInfo: string, size of the array
  //  e.g: UInt<8>[3][2] is an
  //  2-len AG_ARRAY that includes
  //  3-len INT_TYPE with width = 8
  P_AG_ARRAY,
  // A aggregate/bundle
  //  child: mutiple P_FIELD and P_FLIP_FIELD
  P_AG_FIELDS,
  // Clock signal, it's TypeInfo will be `clock = true`, `reset = UINTREST`
  P_Clock,
  // ASync-reset signal
  P_ASYRESET,
  // Sync-reset signal
  P_RESET,
  // SInt or UInt
  //  width: when unknown, -1
  //  sign:  when signed, true
  P_INT_TYPE,
  P_PROBE,
  P_EXPR_INT_NOINIT,
  P_EXPR_INT_INIT,
  P_EXPR_MUX,
  P_STATEMENTS,
  P_PRINTF,
  P_EXPRS,
  // An assert
  //  child0: clock
  //  child1: enable
  //  child2: predicate
  //  [child3]: P_EXPRS, arguments to format string
  //  extrainfo: format string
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
