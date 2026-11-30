/**
 * @file PNode.cpp
 * @brief PNode class functions implementions
 */

#include "common.h"

void PNode::appendChild(PNode* p) {
  if (p) child.push_back(p);
}
void PNode::appendExtraInfo(const char* info) {
  Assert(extraCount < MAX_EXTRA_INFO,
         "extraInfo count exceeds MAX_EXTRA_INFO (%u)", MAX_EXTRA_INFO);
  extraInfo[extraCount++] = info ? info : "";
}
void PNode::appendChildList(PList* plist) {
  if (plist) child.insert(child.end(), plist->siblings.begin(), plist->siblings.end());
}
void PNode::setWidth(int _width) { width = _width; }

int PNode::getChildNum() { return child.size(); }

PNode* PNode::getChild(int idx) {
  Assert(idx < (int)child.size(), "idx %d is outof bound(%ld)", idx, child.size()); return child[idx];
}

const char* PNode::getExtra(int idx) const {
  Assert(idx >= 0 && idx < extraCount, "extra idx %d is out of bound (%u)", idx, extraCount);
  return extraInfo[idx];
}

const char* ParseArena::dupStr(const char* s, size_t len) {
  if (!s) return nullptr;
  if (len == 0) return "";
  const size_t need = len + 1;
  if (strBlocks.empty() || strBlocks.back().cap - strBlocks.back().used < need) {
    const size_t prevCap = strBlocks.empty() ? 0 : strBlocks.back().cap;
    const size_t nextCap = prevCap == 0 ? INITIAL_CHAR_BLOCK : std::min(prevCap * 2, MAX_CHAR_BLOCK);
    const size_t blockCap = std::max(nextCap, need);
    strBlocks.push_back(CharBlock{std::make_unique<char[]>(blockCap), 0, blockCap});
  }
  CharBlock& blk = strBlocks.back();
  char* dst = blk.data.get() + blk.used;
  std::memcpy(dst, s, len);
  dst[len] = '\0';
  blk.used += need;
  return dst;
}

const char* ParseArena::dupStr(const char* s) {
  return s ? dupStr(s, std::strlen(s)) : nullptr;
}

PNode* ParseArena::newPNode(PNodeType type, int lineno) {
  return &nodes.emplace_back(type, lineno);
}

PNode* ParseArena::newPNode(PNodeType type, int lineno, const char* name,
                            std::initializer_list<PNode*> children) {
  PNode* parent = &nodes.emplace_back(type, lineno);
  if (name) parent->name = name;
  if (children.size() > 0) {
    parent->child.assign(children.begin(), children.end());
  }
  return parent;
}

PNode* ParseArena::newPNodeWithInfo(PNodeType type, int lineno, const char* info, const char* name,
                                    std::initializer_list<PNode*> children) {
  PNode* parent = &nodes.emplace_back(type, lineno);
  if (info) parent->info = info;
  if (name) parent->name = name;
  if (children.size() > 0) {
    parent->child.assign(children.begin(), children.end());
  }
  return parent;
}

PList* ParseArena::newPList() {
  return &lists.emplace_back();
}

PList* ParseArena::newPList(PNode* first) {
  return &lists.emplace_back(first);
}

void PList::append(PNode* pnode) {
  if (pnode) siblings.push_back(pnode);
}

void PList::concat(PList* plist) {
  if (!plist) return;
  siblings.insert(siblings.end(), plist->siblings.begin(), plist->siblings.end());
}
