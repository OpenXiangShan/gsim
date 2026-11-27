/**
 * @file PNode.cpp
 * @brief PNode class functions implementions
 */

#include "common.h"

void PNode::appendChild(PNode* p) {
  if (p) child.push_back(p);
}
void PNode::appendExtraInfo(const char* info) { extraInfo.push_back(std::string(info)); }
void PNode::appendChildList(PList* plist) {
  if (plist) child.insert(child.end(), plist->siblings.begin(), plist->siblings.end());
}
void PNode::setWidth(int _width) { width = _width; }

int PNode::getChildNum() { return child.size(); }

PNode* PNode::getChild(int idx) {
  Assert(idx < (int)child.size(), "idx %d is outof bound(%ld)", idx, child.size()); return child[idx];
}

PNode* newPNode(PNodeType type, int lineno) {
  return new PNode(type, lineno);
}

PNode* newPNode(PNodeType type, int lineno, const char* name,
                std::initializer_list<PNode*> children) {
  PNode* parent = new PNode(type, lineno);
  if (name) parent->name = name;
  if (children.size() > 0) {
    parent->child.assign(children.begin(), children.end());
  }
  return parent;
}

PNode* newPNodeWithInfo(PNodeType type, int lineno, const char* info, const char* name,
                        std::initializer_list<PNode*> children) {
  PNode* parent = new PNode(type, lineno);
  if (info) parent->info = info;
  if (name) parent->name = name;
  if (children.size() > 0) {
    parent->child.assign(children.begin(), children.end());
  }
  return parent;
}

void PList::append(PNode* pnode) {
  if (pnode) siblings.push_back(pnode);
}

void PList::concat(PList* plist) {
  if (!plist) return;
  siblings.insert(siblings.end(), plist->siblings.begin(), plist->siblings.end());
}
