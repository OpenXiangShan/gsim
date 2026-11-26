#include "common.h"

void graph::reconnectAll() {
  for (SuperNode* super : sortedSuper) {
    for (Node* member : super->member) {
      member->clear_relation();
    }
  }

  for (SuperNode* super : sortedSuper) {
    for (Node* member : super->member) {
      member->updateConnect();
    }
  }
  connectDep();
  reconnectSuper();
}

void graph::connectDep() {
  for (SuperNode* super : sortedSuper) {
    for (Node* member : super->member) {
      if (member->type == NODE_REG_SRC) member->updateDep();
    }
  }
}

void graph::reconnectSuper() {
  for (SuperNode* super : sortedSuper) {
    super->clear_relation();
  }
  for (SuperNode* super : sortedSuper) {
    for (Node* member : super->member) member->constructSuperConnect();
  }
}

void graph::removeNodesNoConnect(NodeStatus status) {
  for (SuperNode* super : sortedSuper) {
    super->member.erase(
      std::remove_if(super->member.begin(), super->member.end(), [&](Node* node) {
        if (node->status != status) return false;
        recordWaveExpression(node);
        if (globalConfig.LogLevel > 1) {
          fprintf(stderr, "[RemoveNodes] remove status=%d name=%s type=%d super=%d\n",
                  status, node->name.c_str(), node->type, super->id);
        }
        return true;
      }),
      super->member.end()
    );
  }
  updateWaveNodes();
  removeEmptySuper();
}

size_t graph::countNodes() {
  size_t ret = 0;
  for (SuperNode* super : sortedSuper) ret += super->member.size();
  return ret;
}

void graph::removeNodes(NodeStatus status) {
  removeNodesNoConnect(status);
  reconnectSuper();
}

void graph::removeEmptySuper() {
  sortedSuper.erase(
    std::remove_if(sortedSuper.begin(), sortedSuper.end(), [](const SuperNode* super) {return (super->superType == SUPER_VALID || super->superType == SUPER_UPDATE_REG) && super->member.size() == 0; }),
    sortedSuper.end()
  );
}

void graph::orderAllNodes() {
  int order = 1;
  for (size_t i = 0; i < sortedSuper.size(); i ++) {
    sortedSuper[i]->order = i;
    for (size_t j = 0; j < sortedSuper[i]->member.size(); j ++) {
      sortedSuper[i]->member[j]->orderInSuper = j;
      sortedSuper[i]->member[j]->order = order ++;
    }
  }
}
