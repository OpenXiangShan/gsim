/*
  Remove deadNodes. A node is a deadNode if it has no successor or all successors are also deadNodes.
  must be called after topo-sort
*/
#include "common.h"
#include "SemanticNodeExchange.h"
#include <stack>

static std::set<Node*> nodesInUpdateTree;

void getENodeRelyNodes(ENode* enode, std::set<Node*>& allNodes) {
  std::stack<ENode*> s;
  s.push(enode);
  while (!s.empty()) {
    ENode* top = s.top();
    s.pop();
    Node* prevNode = top->getNode();
    if (prevNode) allNodes.insert(prevNode);
    for (size_t i = 0; i < top->getChildNum(); i ++) {
      if (top->getChild(i)) s.push(top->getChild(i));
    }
  }
}

void ExpTree::getRelyNodes(std::set<Node*>& allNodes) {
  getENodeRelyNodes(getRoot(), allNodes);
  for (ENode* child : getlval()->child) {
    getENodeRelyNodes(child, allNodes);
  }
}

bool anyOuterEdge(Node* node) {
  bool ret = false;
  for (Node* next : node->next) {
    if (next == node || (node->type == NODE_REG_SRC && next == node->getDst())
      || next->status == DEAD_NODE /* point to dead registers */) continue;
    ret = true;
  }
  return ret;
}

void graph::removeDeadNodes() {
  static int passId = 0;
  const int curPass = passId ++;
  if (globalConfig.LogLevel > 1) {
    fprintf(stderr, "[RemoveDeadNodes] pass %d start\n", curPass);
  }
  std::set<Node*> visited;
  std::stack<Node*> s;
  SemanticNodeExchange* trace = semanticNodeExchange;
  auto add = [&visited, &s, trace](Node* node, const char* reason, Node* dependency = nullptr) {
    Assert(node, "DCE encountered a missing state or dependency Node");
    if (visited.find(node) == visited.end()) {
      s.push(node);
      visited.insert(node);
      if (trace && trace->hasBeforeNode(node)) {
        trace->retain(node, reason, dependency && trace->hasBeforeNode(dependency) ? dependency : nullptr);
      }
    }
  };
  for (Node* outNode : output) add(outNode, "observable_output_root");
  for (Node* special : specialNodes) add(special, "observable_effect_root");
  for (SuperNode* super : sortedSuper) {
    for (Node* member : super->member) {
      if (member->type == NODE_EXT || member->type == NODE_EXT_IN || member->type == NODE_EXT_OUT)
        add(member, "external_boundary_root");
    }
  }
  while (!s.empty()) {
    Node* top = s.top();
    s.pop();
    for (Node* prev : top->prev) {
      add(prev, "live_native_prev_dependency", top);
    }
    // The clock is an actual state/event operand, even when clockOptimize
    // has normalized its expression. It is not part of updateConnect().
    if (top->clock) add(top->clock, "live_clock_dependency", top);
    if (top->type == NODE_REG_SRC) {
      add(top->getDst(), "live_state_next", top);
      std::set<Node*> resetNodes;
      if (top->resetTree) top->resetTree->getRelyNodes(resetNodes);
      for (Node* node : resetNodes) add(node, "live_state_reset_dependency", top);
    } else if (top->type == NODE_READER) {
      Node* memory = top->parent;
      for (Node* port : memory->member) {
        if (port->type == NODE_WRITER || port->type == NODE_READWRITER)
          add(port, "live_memory_reader_writer", top);
      }
    } else if (top->type == NODE_EXT_OUT) {
      Node* ext = top->parent;
      for (Node* member : ext->member) add(member, "live_external_member", top);
    }
  }

  for (SuperNode* super : sortedSuper) {
    for (Node* node : super->member) {
      if (node->type == NODE_INP || node->type == NODE_OUT) {
        if (trace && !visited.count(node)) trace->retain(node, "protected_interface_boundary");
        continue;
      }
      if (visited.find(node) == visited.end()) {
        if (globalConfig.LogLevel > 1) {
          fprintf(stderr, "[RemoveDeadNodes] pass %d mark dead: %s type=%d super=%d line=%d\n",
                  curPass, node->name.c_str(), node->type, super->id, __LINE__);
        }
        if (trace) trace->erase(node, node->type == NODE_REG_SRC || node->type == NODE_REG_DST ?
                                "unobservable_state_family" : "no_observable_demand");
        node->status = DEAD_NODE;
      }
    }
  }

  /* counters */
  size_t totalNodes = countNodes();
  size_t totalSuper = sortedSuper.size();

  removeNodes(DEAD_NODE);
  regsrc.erase(
    std::remove_if(regsrc.begin(), regsrc.end(), [](const Node* n){ return n->status == DEAD_NODE; }),
        regsrc.end()
  );

  for (size_t i = 0; i < memory.size(); i ++) {
    Node* mem = memory[i];
    mem->member.erase(
      std::remove_if(mem->member.begin(), mem->member.end(), [](const Node* n) {return n->status == DEAD_NODE; }),
      mem->member.end()
    );
    if (mem->member.size() == 0) {
      if (trace) trace->erase(mem, "memory_without_live_ports");
      mem->status = DEAD_NODE;
      memory.erase(memory.begin() + i);
      i --;
    } else if (trace) {
      trace->retain(mem, "storage_with_live_port", mem->member.front());
    }
  }
  reconnectAll();
  if (trace) trace->commitPass();

  size_t optimizedNodes = countNodes();
  size_t optimizedSuper = sortedSuper.size();

  printf("[removeDeadNodes] remove %ld deadNodes (%ld -> %ld)\n", totalNodes - optimizedNodes, totalNodes, optimizedNodes);
  printf("[removeDeadNodes] remove %ld superNodes (%ld -> %ld)\n", totalSuper - optimizedSuper, totalSuper, optimizedSuper);
  if (globalConfig.LogLevel > 1) {
    fprintf(stderr, "[RemoveDeadNodes] pass %d done (removed %ld nodes)\n", curPass, totalNodes - optimizedNodes);
  }

}
