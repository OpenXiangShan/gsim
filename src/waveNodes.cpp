#include "common.h"

// Keep expression traversal iterative: recovery DAGs can have very deep chains.
template <typename Visit>
static void visitWaveExpr(std::initializer_list<ENode*> roots, Visit visit) {
  std::vector<ENode*> pending(roots);
  while (!pending.empty()) {
    ENode* expr = pending.back();
    pending.pop_back();
    if (!expr) continue;
    visit(expr);
    for (ENode* child : expr->child) pending.push_back(child);
  }
}

static void waveReferences(ENode* root, std::set<Node*>& nodes) {
  visitWaveExpr({root}, [&](ENode* expr) {
    if (expr->getNode()) nodes.insert(expr->getNode());
    if (expr->opType == OP_READ_MEM) nodes.insert(expr->memoryNode);
  });
}

static void waveDependencies(Node* node, std::set<Node*>& nodes) {
  for (ExpTree* tree : node->assignTree) {
    waveReferences(tree->getRoot(), nodes);
    for (ENode* index : tree->getlval()->child) waveReferences(index, nodes);
  }
}

static Node* waveTemporary(Node* node, const std::string& name) {
  Node* value = node->dup(NODE_OTHERS, name);
  // Normalize signed values from logical width to native storage when referenced.
  value->nodeIsRoot = true;
  return value;
}

static bool waveNodeAllowed(Node* node) {
  if (node->width <= 0) return false;
  if (globalConfig.TraceFstNoNext && (node->type == NODE_REG_DST ||
      (node->name.size() >= 5 && node->name.compare(node->name.size() - 5, 5, "$NEXT") == 0))) return false;
  size_t limit = globalConfig.FstMaxArrayElems;
  if (globalConfig.FstMaxArrayWidth) {
    size_t widthLimit = globalConfig.FstMaxArrayWidth / node->width;
    if (!widthLimit) return false;
    limit = limit ? std::min(limit, widthLimit) : widthLimit;
  }
  size_t count = 1;
  std::vector<int> dims(node->dimension);
  if (node->type == NODE_MEMORY) dims.push_back(node->depth);
  for (int dim : dims) {
    if (dim <= 0) return false; // Empty arrays have no waveform elements.
    if (!limit) continue;
    size_t padded = upperPower2(dim);
    if (padded && count > limit / padded) {
      fprintf(stderr, "[gsim] skip waveform for %s: elements exceed limit %zu\n",
              node->name.c_str(), limit);
      return false;
    }
    count *= padded;
  }
  return true;
}

void graph::addWaveNode(Node* node) {
  if (!waveNodeAllowed(node)) return;
  Node* signal = node->dup();
  if (node->type == NODE_MEMORY) signal->depth = node->depth;
  ENode* value = new ENode(node);
  value->setWidth(node->width, node->sign);
  waveNodes.emplace(signal, new ExpTree(value, signal));
}

void graph::initWaveNodes() {
  if (!globalConfig.TraceFst || waveNodesInitialized) return;
  waveNodesInitialized = true;
  auto collect = [&](Node* node) {
    if (!node->retained || node->type == NODE_SPECIAL) return;
    addWaveNode(node);
  };
  for (SuperNode* super : sortedSuper) {
    for (Node* node : super->member) collect(node);
  }
  for (Node* mem : memory) collect(mem);
  updateWaveNodes();
}

void graph::recordWaveReplacement(Node* node, ENode* replacement) {
  if (!waveRequired.count(node) || !replacement || waveReplacements.count(node)) return;
  ENode* value = replacement->dup();
  if (value->width < 0 && value->getNode()) {
    value->setWidth(value->getNode()->width, value->getNode()->sign);
  }
  // The first replacement describes the value before this round of optimization.
  waveReplacements.emplace(node, value);
}

void graph::recordWaveConstant(Node* node) {
  if (!waveRequired.count(node) || !node->computeInfo || waveReplacements.count(node)) return;
  char* text = mpz_get_str(nullptr, 10, node->computeInfo->consVal);
  ENode* constant = allocIntEnode(node->width, text, node->sign);
  free(text);
  if (node->isArray() && node->type != NODE_MEMORY) {
    // Keep the shape: a uniform constant array still returns zero for an
    // out-of-bounds dynamic index, whereas a scalar constant loses that check.
    Node* value = waveTemporary(node, format("gsimWaveValue%zu", waveValues.size()));
    value->assignTree.push_back(new ExpTree(constant, value));
    waveValues.insert(value);
    recordWaveReplacement(node, new ENode(value));
  } else recordWaveReplacement(node, constant);
}

static bool isWaveState(Node* node) {
  switch (node->type) {
    case NODE_INP:
    case NODE_REG_SRC:
    case NODE_MEMORY:
    case NODE_READER:
    case NODE_READWRITER:
    case NODE_EXT_OUT:
      return true;
    default:
      return false;
  }
}

Node* graph::makeWaveExpression(Node* node) {
  Node* value = waveTemporary(node, format("gsimWaveValue%zu", waveValues.size()));
  waveValues.insert(value);
  for (ExpTree* tree : node->assignTree) {
    ExpTree* copy = tree->dup();
    copy->getlval()->setNode(value);
    // A writer's observed value is its data; dumping must never write memory.
    visitWaveExpr({copy->getRoot()}, [](ENode* expr) {
      if (expr->opType == OP_WRITE_MEM) *expr = *expr->getChild(1)->dup();
    });
    value->assignTree.push_back(copy);
  }
  return value;
}

void graph::recordWaveExpression(Node* node) {
  if (waveReplacements.count(node) || !waveRequired.count(node)) return;
  // State has to survive unless another pass supplies an equivalent value.
  Assert(!isWaveState(node), "cannot reconstruct state %s", node->name.c_str());
  recordWaveReplacement(node, new ENode(makeWaveExpression(node)));
}

void graph::updateWaveNodes() {
  if (waveNodes.empty()) return;
  if (!waveReplacements.empty()) {
    auto update = [&](ExpTree* tree) {
      tree->replace(waveReplacements);
      // Constant memories are uniform; replace reads as well as direct references.
      visitWaveExpr({tree->getRoot(), tree->getlval()}, [&](ENode* expr) {
        if (expr->opType != OP_READ_MEM) return;
        auto it = waveReplacements.find(expr->memoryNode);
        if (it == waveReplacements.end()) return;
        Assert(it->second->opType == OP_INT, "nonconstant replacement for memory");
        *expr = *it->second->dup();
      });
    };
    for (auto& [signal, tree] : waveNodes) update(tree);
    for (Node* value : waveValues) {
      for (ExpTree* tree : value->assignTree) update(tree);
    }
    waveReplacements.clear();
  }

  waveRequired.clear();
  waveStateRoots.clear();
  std::set<Node*> pending;
  for (auto& [signal, tree] : waveNodes) waveReferences(tree->getRoot(), pending);
  while (!pending.empty()) {
    Node* node = *pending.begin();
    pending.erase(pending.begin());
    if (!waveRequired.insert(node).second) continue;
    if (isWaveState(node)) {
      // Sampled ports (readers/readwriters) and state cannot in general be
      // recovered from memory after the step.
      waveStateRoots.insert(node);
    } else {
      waveDependencies(node, pending);
    }
  }
}

void graph::prepareWaveNodes(const std::vector<ExpTree*>& retainedTrees,
                             const std::set<Node*>& runtimeFields) {
  if (retainedTrees.empty()) return;
  Assert(waveReplacements.empty(), "unapplied waveform replacements before emission");
  std::map<Node*, Node*> resolved;
  std::vector<ExpTree*> pending(retainedTrees);
  auto resolve = [&](Node* node) -> Node* {
    if (runtimeFields.count(node)) return node;
    auto [it, inserted] = resolved.emplace(node, node);
    if (!inserted) return it->second;
    if (!waveValues.count(node)) {
      // A local runtime value cannot be read from a dump function. Recompute it there.
      Assert(node->isLocal() || node->type == NODE_WRITER || node->type == NODE_REG_RESET,
             "waveform dependency %s is not a runtime field", node->name.c_str());
      it->second = makeWaveExpression(node);
    }
    for (ExpTree* tree : it->second->assignTree) pending.push_back(tree);
    return it->second;
  };
  auto visitRef = [&](ENode* expr) {
    if (Node* ref = expr->getNode()) expr->setNode(resolve(ref));
    if (expr->opType == OP_READ_MEM) {
      Assert(runtimeFields.count(expr->memoryNode),
             "waveform memory %s is not a runtime field", expr->memoryNode->name.c_str());
    }
  };
  while (!pending.empty()) {
    ExpTree* tree = pending.back();
    pending.pop_back();
    visitWaveExpr({tree->getRoot()}, visitRef);
    for (ENode* index : tree->getlval()->child) visitWaveExpr({index}, visitRef);
  }
}

void graph::waveValueInstructions(const std::vector<Node*>& signals,
                                 std::vector<InstInfo>& insts,
                                 std::map<Node*, std::string>& access) {
  std::set<Node*> emitted;
  std::set<Node*> visiting;
  std::map<Node*, Node*> runtimeRefs;
  auto runtimeRef = [&](Node* node) {
    Assert(!node->isLocal() && node->type != NODE_WRITER && node->type != NODE_REG_RESET,
           "waveform references local node %s", node->name.c_str());
    auto [it, inserted] = runtimeRefs.emplace(node, nullptr);
    if (inserted) {
      it->second = node->dup(node->type, "this->" + node->name);
      it->second->nodeIsRoot = node->nodeIsRoot;
    }
    return it->second;
  };
  auto emitTrees = [&](Node* value) {
    std::string declaration = widthUType(value->width) + " " + value->name;
    for (int dim : value->dimension) declaration += format("[%d]", upperPower2(dim));
    insts.emplace_back(declaration + " = {};");
    StmtTree statements;
    statements.root = new StmtNode(OP_STMT_SEQ);
    std::vector<int> prevPath, nodePath;
    for (ExpTree* tree : value->assignTree) {
      ExpTree* copy = tree->dup();
      visitWaveExpr({copy->getRoot(), copy->getlval()}, [&](ENode* expr) {
        Node* ref = expr->getNode();
        if (ref && ref != value && !waveValues.count(ref)) expr->setNode(runtimeRef(ref));
        if (expr->opType == OP_READ_MEM) expr->memoryNode = runtimeRef(expr->memoryNode);
      });
      statements.mergeExpTree(copy, prevPath, nodePath, nullptr);
    }
    statements.compute(insts);
  };
  auto emitValue = [&](Node* root) {
    // Recovery DAGs can contain very long chains of removed nodes. Keep DFS
    // frames on the heap rather than recursing through the host C++ stack.
    std::vector<std::pair<Node*, bool>> pending{{root, false}};
    while (!pending.empty()) {
      auto [value, finish] = pending.back();
      pending.pop_back();
      if (emitted.count(value)) continue;
      if (finish) {
        emitTrees(value);
        visiting.erase(value);
        emitted.insert(value);
        continue;
      }
      Assert(visiting.insert(value).second, "cyclic waveform expression %s", value->name.c_str());
      pending.emplace_back(value, true);
      std::set<Node*> dependencies;
      waveDependencies(value, dependencies);
      for (auto it = dependencies.rbegin(); it != dependencies.rend(); ++ it) {
        Node* dependency = *it;
        if (dependency == value) continue; // Partial assignments use the initialized value.
        if (waveValues.count(dependency)) pending.emplace_back(dependency, false);
      }
    }
  };
  for (Node* signal : signals) {
    ENode* expr = waveNodes.at(signal)->getRoot();
    std::set<Node*> dependencies;
    waveReferences(expr, dependencies);
    for (Node* dependency : dependencies) {
      if (waveValues.count(dependency)) emitValue(dependency);
    }
    Node* source = expr->getNode();
    if (source && expr->child.empty() && source->width == signal->width) {
      access[signal] = waveValues.count(source) ? source->name : runtimeRef(source)->name;
    } else {
      Node* value = waveTemporary(signal, format("gsimWaveSignal%d", signal->id));
      if (signal->type == NODE_MEMORY) value->dimension.clear(); // Uniform constant memory.
      ExpTree* tree = new ExpTree(expr->dup(), value);
      tree->matchWidth(value->width);
      value->assignTree.push_back(tree);
      emitTrees(value);
      access[signal] = value->name;
    }
  }
}
