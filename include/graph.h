/*
  graph class which describe the whole design graph
*/

#ifndef GRAPH_H
#define GRAPH_H

class graph {
 private:
  FILE *srcFp;
  int srcFileIdx;
  int srcFileBytes;

  bool __emitSrc(int indent, bool canNewFile, bool alreadyEndFunc, const char *nextFuncDef, const char *fmt, ...);
  void emitPrintf();
  void emitAssert();
  void activateNext(Node* node, std::set<int>& nextNodeId, std::string oldName, bool inStep, std::string flagName, int indent);
  void activateUncondNext(Node* node, std::set<int>& activateId, bool inStep, std::string flagName, int indent);

  FILE* genHeaderStart();
  void genNodeDef(FILE* fp, Node* node);
  void genInterfaceInput(Node* input);
  void genInterfaceOutput(Node* output);
  void genStep(int subStepIdxMax);
  void genDump();
  void genHeaderEnd(FILE* fp);
  int genNodeStepStart(SuperNode* node, uint64_t mask, int idx, std::string flagName, int indent);
  int genNodeStepEnd(SuperNode* node, int indent);
  void genMemInit(Node* node);
  void nodeDisplay(Node* member, int indent);
  void genMemRead(FILE* fp);
  int genActivate();
  void genUpdateRegister(FILE* fp);
  void genMemWrite(FILE* fp);
  void saveDiffRegs();
  void genResetAll();
  void genResetDef(SuperNode* super, bool isUIntReset, int indent);
  void genResetActivation(SuperNode* super, bool isUIntReset, int indent, int resetId);
  void genResetDecl(FILE* fp);
  int translateInst(InstInfo inst, int indent, std::string flagName);
  void genSuperEval(SuperNode* super, std::string flagName, int indent);
  void removeNodesNoConnect(NodeStatus status);
  void initWaveNodes();
  void addWaveNode(Node* node);
  void recordWaveReplacement(Node* node, ENode* replacement);
  void recordWaveExpression(Node* node);
  void recordWaveConstant(Node* node);
  void updateWaveNodes();
  Node* makeWaveExpression(Node* node);
  void prepareWaveNodes(const std::vector<ExpTree*>& retainedTrees,
                        const std::set<Node*>& runtimeFields);
  void waveValueInstructions(const std::vector<Node*>& signals,
                             std::vector<InstInfo>& insts,
                             std::map<Node*, std::string>& access);
  bool waveNodesInitialized = false;
  // Wave-only values form a shared expression DAG; they never enter sortedSuper.
  std::set<Node*> waveValues;
  std::set<Node*> waveRequired;
  std::set<Node*> waveStateRoots;
  // Replacements apply once per batch (not transitively): targets must survive
  // until the next updateWaveNodes() or already be pre-composed.
  std::map<Node*, ENode*> waveReplacements;
  void reconnectSuper();
  void reconnectAll();
  void resetAnalysis();
  /* graphPartition */
  void mergeWhenNodes();
  void mergeResetAll();
  void mergeOut1();
  void mergeIn1();
  void mergeSublings();
  void splitArrayNode(Node* node);
  void checkNodeSplit(Node* node);
  void splitOptionalArray();
  void constantMemory();
  void orderAllNodes();
  void genDiffSig(FILE* fp, Node* node);
  void graphCoarsen();
  void graphInitPartition();
  void graphRefine();
  void resort();
  void detectSortedSuperLoop();
  void when2mux();
 public:
  std::vector<Node*> allNodes;
  std::vector<Node*> input;
  std::vector<Node*> output;
  std::vector<Node*> regsrc;
  std::vector<Node*> sorted;
  std::vector<Node*> memory;
  std::vector<Node*> external;
  std::set<Node*> halfConstantArray;
  std::vector<Node*> specialNodes;
  /* used before toposort */
  // Sources of prev/next connectivity; topoSort filters depPrev separately.
  std::vector<SuperNode*> supersrc;
  /* used after toposort */
  std::vector<SuperNode*> sortedSuper;
  std::vector<SuperNode*> allReset;
  // Keys are immutable signal declarations; trees refer to runtime or wave-only values.
  std::map<Node*, ExpTree*> waveNodes;
  std::vector<std::string> extDecl;
  std::string name;
  int nodeNum = 0;
  void addReg(Node* reg) {
    regsrc.push_back(reg);
  }
  void detectLoop();
  void topoSort();
  void instsGenerator();
  void cppEmitter();
  void usedBits();
  void traversal();
  void traversalNoTree();
  void splitArray();
  void removeDeadNodes();
  void aliasAnalysis();
  size_t countNodes();
  void removeEmptySuper();
  void removeNodes(NodeStatus status);
  void mergeRegister();
  void clockOptimize(std::map<std::string, Node*>& allSignals);
  void constantAnalysis();
  void constructRegs();
  void commonExpr();
  void splitNodes();
  void replicationOpt();
  void perfAnalysis();
  void exprOpt();
  void patternDetect();
  void graphPartition();
  void MFFCPartition();
  void mergeEssentSmallSubling(size_t maxSize, double sim);
  void essentPartition();
  void inferAllWidth();
  void dump(std::string FileName);
  void depthPerf();
  void generateStmtTree();
  void connectDep();
};

#endif
