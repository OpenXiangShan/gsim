#ifndef GSIM_PARTITION_TRACE_H
#define GSIM_PARTITION_TRACE_H

#include "common.h"

#include <fstream>
#include <string_view>

class PartitionTrace {
public:
  explicit PartitionTrace(const std::string& path);
  ~PartitionTrace();
  void finish();
  void snapshot(std::string_view stage, const std::vector<SuperNode*>& supers);
  void identify(const std::vector<SuperNode*>& supers);
  void decision(std::string_view rule, const SuperNode* source, const SuperNode* target,
                std::string_view reason, bool prepend = false);

  template<typename... Fields>
  void row(std::string_view kind, const Fields&... fields) {
    file << kind;
    ((file << '\t' << fields), ...);
    file << '\n';
  }

private:
  std::ofstream file;
  uint64_t sequence = 0;
};

extern PartitionTrace* partitionTrace;

#endif
