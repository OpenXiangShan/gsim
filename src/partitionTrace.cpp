#include "partitionTrace.h"

PartitionTrace* partitionTrace = nullptr;

namespace {
template<typename Nodes>
std::string ids(const Nodes& nodes) {
  std::string result;
  for (auto* node : nodes) {
    if (!result.empty()) result += ',';
    result += std::to_string(node->id);
  }
  return result;
}

std::string qualifiedName(const Node& node) {
  std::string result;
  bool first = true;
  for (const auto& part : node.identityPath()) {
    if (!first) result += '.';
    first = false;
    for (const char character : part) {
      switch (character) {
        case '\\': result += "\\\\"; break;
        case '\t': result += "\\t"; break;
        case '\n': result += "\\n"; break;
        case '\r': result += "\\r"; break;
        default: result += character; break;
      }
    }
  }
  return result;
}
}

PartitionTrace::PartitionTrace(const std::string& path) : file(path) {
  Assert(file.good(), "Cannot open partition trace %s", path.c_str());
  partitionTrace = this;
}

PartitionTrace::~PartitionTrace() {
  partitionTrace = nullptr;
}

void PartitionTrace::finish() {
  file.close();
  Assert(!file.fail(), "Failed writing partition trace");
}

void PartitionTrace::identify(const std::vector<SuperNode*>& supers) {
  for (const auto* super : supers) {
    for (const auto* member : super->member) {
      row("node", member->id, super->superType != SUPER_VALID);
      row("semantic", member->id, member->id, qualifiedName(*member));
    }
  }
}

void PartitionTrace::snapshot(std::string_view stage, const std::vector<SuperNode*>& supers) {
  for (size_t index = 0; index < supers.size(); ++index) {
    const auto* super = supers[index];
    row("super", stage, index, super->id, super->superType != SUPER_VALID, ids(super->member));
    for (auto* successor : super->depNext)
      row("edge", stage, super->id, successor->id,
          super->next.count(successor) ? "data" : "order");
  }
}

void PartitionTrace::decision(std::string_view rule, const SuperNode* source,
                              const SuperNode* target, std::string_view reason, bool prepend) {
  row("decision", sequence++, rule, source->id, target->id, reason, prepend ? "prepend" : "append",
      source->member.size(), target->member.size(), ids(source->prev), ids(source->next),
      ids(source->depPrev), ids(source->depNext), ids(target->depPrev), ids(target->depNext));
}
