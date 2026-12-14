#ifndef CONFIG_H
#define CONFIG_H

#include <cstddef>
#include <set>
#include <string>

struct Config {
  bool EnableDumpGraph;
  bool DumpGraphDot;
  bool DumpGraphJson;
  bool DumpAssignTree;
  bool DumpConstStatus;
  bool TraceFst;
  size_t FstMaxArrayElems;
  size_t FstMaxArrayWidth;
  bool TraceFstNoNext;
  std::string TraceFstHeader;
  bool ParseOnly;
  std::string OutputDir;
  int SuperNodeMaxSize;
  uint32_t cppMaxSizeKB;
  std::string sep_module;
  std::string sep_aggr;
  int MergeWhenSize;
  int When2muxBound;
  int LogLevel;
  int NumThreads;
  std::set<std::string> DumpStages;
  Config();
};

extern Config globalConfig;

#endif
