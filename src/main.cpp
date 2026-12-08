/**
 * @file main.cpp
 * @brief start entry
 */

#include <stdio.h>

#include "common.h"
#include "structureStats.h"
#include "graph.h"
#include "SemanticNodeExchange.h"
#include <array>
#include <chrono>
#include <filesystem>
#include <iomanip>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <time.h>

#include <sstream>
#include <getopt.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/wait.h>

#ifndef GSIM_VERSION
#define GSIM_VERSION "UNKNOWN"
#endif

#ifndef GSIM_BUILD_DATE
#define GSIM_BUILD_DATE "UNKNOWN"
#endif

#ifndef GSIM_CXX_VERSION
#define GSIM_CXX_VERSION "UNKNOWN"
#endif

PNode* parseFIR(char *strbuf);
void preorder_traversal(PNode* root);
graph* AST2Graph(PNode* root);
void inferAllWidth();

Config::Config() {
  EnableDumpGraph = false;
  DumpGraphDot = false;
  DumpGraphJson = false;
  DumpGraphStats = false;
  DumpAssignTree = false;
  DumpExpressions = false;
  ExpressionClosure = "combinational";
  ExpressionMaxNodes = 2000000;
  DumpConstStatus = false;
  OutputDir = ".";
  StopAfterStage.clear();
  SuperNodeMaxSize = 35;
  cppMaxSizeKB = -1;
  sep_module = "$";
  sep_aggr = "$$";
  MergeWhenSize = 5;
  When2muxBound = 2;
  LogLevel = 0;
}
Config globalConfig;
static std::optional<std::chrono::steady_clock::time_point> f32WindowStart;
static std::optional<std::chrono::steady_clock::time_point> f33WindowStart;
static std::optional<std::chrono::steady_clock::time_point> f34WindowStart;
static int batchRead = -1;
static int batchWrite = -1;

struct WindowPass {
  const char* stage;
  const char* logical;
  const char* boundary;
};

static constexpr std::array<WindowPass, 2> f33Passes{{
    {"ConstantAnalysis", "constant-analysis#0", "Q0"},
    {"RemoveDeadNodes2", "dead-code-elim#2", "Q1"},
}};
static constexpr std::array<WindowPass, 4> f34Passes{{
    {"AliasAnalysis", "alias-analysis#0", "R0"},
    {"PatternDetect", "pattern-detect#0", "R1"},
    {"CommonExpr", "common-expr#0", "R2"},
    {"RemoveDeadNodes3", "dead-code-elim#3", "R3"},
}};

static int passIndex(const WindowPass* passes, size_t size, std::string_view stage) {
  for (size_t index = 0; index < size; ++index)
    if (stage == passes[index].stage) return index;
  return -1;
}

static int batchPassIndex(std::string_view stage) {
  return globalConfig.F34Calibration ? passIndex(f34Passes.data(), f34Passes.size(), stage)
                                    : passIndex(f33Passes.data(), f33Passes.size(), stage);
}

static void transferBatch(int fd, void* buffer, size_t size, bool sending) {
  char* cursor = static_cast<char*>(buffer);
  while (size) {
    const auto count = sending ? write(fd, cursor, size) : read(fd, cursor, size);
    if (count < 0 && errno == EINTR) continue;
    if (count <= 0) throw std::runtime_error("Calibration worker communication failed");
    cursor += count;
    size -= count;
  }
}

static void batchReady(const char* stage) {
  if (batchRead < 0) return;
  const int index = batchPassIndex(stage);
  if (index < 0) return;
  char token = '0' + index;
  transferBatch(batchWrite, &token, 1, true);
  transferBatch(batchRead, &token, 1, false);
  if (token != 'G') throw std::runtime_error("Invalid calibration command");
}

static void batchFinished(const char* stage, double seconds) {
  if (batchRead < 0 || batchPassIndex(stage) < 0) return;
  transferBatch(batchWrite, &seconds, sizeof(seconds), true);
  char token;
  transferBatch(batchRead, &token, 1, false);
  if (token != 'S') throw std::runtime_error("Invalid calibration snapshot command");
}

static std::set<std::string> parseStageList(const std::string& arg) {
  std::set<std::string> stages;
  std::stringstream ss(arg);
  std::string token;
  while (std::getline(ss, token, ',')) {
    if (!token.empty()) stages.insert(token);
  }
  return stages;
}

static inline bool shouldDumpStage(const std::string& name) {
  return globalConfig.DumpStages.empty() || globalConfig.DumpStages.count(name);
}

static inline bool shouldStopAfterStage(const std::string& name) {
  return !globalConfig.StopAfterStage.empty() && globalConfig.StopAfterStage == name;
}

static const char* postDceSnapshotPoint(const std::string& stage) {
  if (stage == "RemoveDeadNodes0") return "P0";
  if (stage == "ExprOpt") return "P1";
  if (stage == "UsedBits") return "P2";
  if (stage == "SplitNodes") return "P3";
  if (stage == "RemoveDeadNodes1") return "P4";
  return nullptr;
}

static const char* f33SnapshotPoint(const std::string& stage) {
  if (stage == "RemoveDeadNodes1") return "Q0";
  if (stage == "ConstantAnalysis") return "Q1";
  if (stage == "RemoveDeadNodes2") return "Q2";
  return nullptr;
}

static const char* snapshotPoint(const std::string& stage) {
  const auto& selection = globalConfig.SemanticNodeExchangeStage;
  if (selection == "F32") return postDceSnapshotPoint(stage);
  if (selection == "F33") return f33SnapshotPoint(stage);
  if (selection == "F34" || selection == "F34R0" || selection == "F34Alias") {
    if (stage == "RemoveDeadNodes2") return "R0";
    if (selection == "F34R0") return nullptr;
    if (stage == "AliasAnalysis") return "R1";
    if (selection == "F34Alias") return nullptr;
    if (stage == "PatternDetect") return "R2";
    if (stage == "CommonExpr") return "R3";
    if (stage == "RemoveDeadNodes3") return "R4";
  }
  return nullptr;
}

static std::string jsonQuote(const std::string& value) {
  std::ostringstream output;
  output << '"';
  for (const unsigned char character : value) {
    if (character == '\\' || character == '"') output << '\\' << character;
    else if (character < 0x20)
      output << "\\u" << std::hex << std::setw(4) << std::setfill('0') << unsigned(character) << std::dec;
    else output << character;
  }
  output << '"';
  return output.str();
}

// CLOCK_MONOTONIC shares the epoch used by the external Python supervisor.
static void recordStageEvent(const char* stage, const char* event, double wallSeconds = 0) {
  if (globalConfig.StageEvents.empty()) return;
  const bool f34 = globalConfig.StopAfterStage == "RemoveDeadNodes3" ||
                   globalConfig.StopAfterStage == "AliasAnalysis";
  const auto* passes = f34 ? f34Passes.data() : f33Passes.data();
  const int index = passIndex(passes, f34 ? f34Passes.size() : f33Passes.size(), stage);
  if (index < 0) return;
  const auto& pass = passes[index];
  struct timespec now;
  if (clock_gettime(CLOCK_MONOTONIC, &now)) throw std::runtime_error("Cannot read monotonic clock");
  static std::ofstream output(globalConfig.StageEvents, std::ios::app);
  if (!output) throw std::runtime_error("Cannot write GSIM stage events");
  output << "{\"engine\":\"gsim\",\"run_id\":" << jsonQuote(globalConfig.RunId)
         << ",\"logical_instance\":" << jsonQuote(pass.logical)
         << ",\"input_boundary\":" << jsonQuote(pass.boundary)
         << ",\"event\":" << jsonQuote(event) << ",\"monotonic_s\":" << std::setprecision(17)
         << (double(now.tv_sec) + double(now.tv_nsec) / 1e9);
  output << ",\"batch_count\":" << globalConfig.CalibrationBatch;
  if (std::string_view(event) == "end") output << ",\"wall_s\":" << wallSeconds;
  output << "}\n";
  output.flush();
  if (!output) throw std::runtime_error("Cannot finish GSIM stage event");
}

static SemanticNodeExchangePass snapshotPass(const std::string& stage) {
  if (stage == "InferAllWidth" || stage == "RemoveDeadNodes0")
    return {"removeDeadNodes", "RemoveDeadNodes#0", "InferAllWidth", "RemoveDeadNodes0", true};
  if (stage == "ExprOpt") return {"exprOpt", "ExprOpt#0", "RemoveDeadNodes0", stage, false};
  if (stage == "UsedBits") return {"usedBits", "UsedBits#0", "ExprOpt", stage, false};
  if (stage == "SplitNodes" || stage == "AfterSplitNodes")
    return {"splitNodes", "SplitNodes#0", "UsedBits", stage, false};
  if (stage == "RemoveDeadNodes1")
    return {"removeDeadNodes", "RemoveDeadNodes1#0", "SplitNodes", stage, true};
  if (stage == "ConstantAnalysis")
    return {"constantAnalysis", "ConstantAnalysis#0", "RemoveDeadNodes1", stage, false};
  if (stage == "RemoveDeadNodes2")
    return {"removeDeadNodes", "RemoveDeadNodes#1", "ConstantAnalysis", stage, true};
  if (stage == "AliasAnalysis") return {"aliasAnalysis", "AliasAnalysis#0", "RemoveDeadNodes2", stage, false};
  if (stage == "PatternDetect") return {"patternDetect", "PatternDetect#0", "AliasAnalysis", stage, false};
  if (stage == "CommonExpr") return {"commonExpr", "CommonExpr#0", "PatternDetect", stage, false};
  if (stage == "RemoveDeadNodes3")
    return {"removeDeadNodes", "RemoveDeadNodes#2", "CommonExpr", stage, true};
  return {};
}

struct TracePass {
  const char* directory;
  SemanticNodeExchangePass pass;
};

static const std::array<TracePass, 14> tracePasses{{
    {"split", {"splitArray", "SplitArray#0", "Init", "SplitArray", false}},
    {"detect-loop", {"detectLoop", "DetectLoop#0", "SplitArray", "DetectLoop", false}},
    {"topo-sort", {"topoSort", "TopoSort#0", "DetectLoop", "TopoSort", false}},
    {"infer-width", {"inferAllWidth", "InferAllWidth#0", "TopoSort", "InferAllWidth", false}},
    {"dce", snapshotPass("RemoveDeadNodes0")},
    {"expr-opt", snapshotPass("ExprOpt")},
    {"used-bits", snapshotPass("UsedBits")},
    {"split-nodes", snapshotPass("SplitNodes")},
    {"dce-1", snapshotPass("RemoveDeadNodes1")},
    {"constant-analysis", snapshotPass("ConstantAnalysis")},
    {"dce-2", snapshotPass("RemoveDeadNodes2")},
    {"alias-analysis", snapshotPass("AliasAnalysis")},
    {"pattern-detect", snapshotPass("PatternDetect")},
    {"common-expr", snapshotPass("CommonExpr")},
}};

static const TracePass* findTracePass(std::string_view name) {
  for (const auto& pass : tracePasses) {
    if (pass.pass.afterStage == name || pass.directory == name) return &pass;
  }
  return nullptr;
}

static std::unique_ptr<SemanticNodeExchange> semanticExchange;
static std::unique_ptr<SemanticNodeExchange> preparation;

static void startStageTrace(graph* g, std::string_view stage) {
  if (stage.empty() || globalConfig.SemanticNodeExchangePath.empty() ||
      globalConfig.SemanticNodeExchangeMode != "trace") return;
  if (stage == "RemoveDeadNodes") stage = "RemoveDeadNodes0";
  const auto* info = findTracePass(stage);
  const auto& selection = globalConfig.SemanticNodeExchangePass;
  constexpr std::string_view resumePrefix = "pipeline-from-";
  const bool tail = std::string_view(selection).substr(0, resumePrefix.size()) == resumePrefix;
  const auto* first = tail ? findTracePass(std::string_view(selection).substr(resumePrefix.size())) : nullptr;
  const bool pipeline = selection == "pipeline" || (tail && first && (!info || info >= first));
  const bool lastDce = stage == "RemoveDeadNodes3";
  if ((!info && !lastDce) || (!pipeline &&
      (info ? selection != info->directory && selection != info->pass.afterStage &&
                  !(selection == "splitArray" && stage == "SplitArray")
            : selection != stage && selection != "dce-3"))) return;
  const auto& directory = globalConfig.SemanticNodeExchangePath;
  auto pass = info ? info->pass : snapshotPass("RemoveDeadNodes3");
  semanticExchange = std::make_unique<SemanticNodeExchange>(*g,
      pipeline ? directory + "/" + (info ? info->directory : "dce-3") : directory,
      "trace", globalConfig.NodeEvolutionInputSha256, pass);
  g->semanticNodeExchange = semanticExchange.get();
}

static void recordStageTiming(std::string stage, const char* scope, double wallSeconds,
                              const std::vector<double>& memberTimes = {}) {
  if (globalConfig.TimingOutput.empty()) return;
  if (stage == "{g->splitArray()}") stage = "SplitArray";
  else if (stage == "{g->detectLoop()}") stage = "DetectLoop";
  else if (stage == "{g->inferAllWidth()}") stage = "InferAllWidth";
  static std::ofstream output(globalConfig.TimingOutput);
  static std::map<std::pair<std::string, std::string>, size_t> instances;
  if (!output) throw std::runtime_error("Cannot write GSIM stage timings");
  const bool dce = stage == "RemoveDeadNodes0" || stage == "RemoveDeadNodes2" || stage == "RemoveDeadNodes3";
  const std::string instanceStage = dce ? "RemoveDeadNodes" : stage;
  auto& nextOrdinal = instances[{instanceStage, scope}];
  if (stage == "RemoveDeadNodes2" && nextOrdinal == 0) nextOrdinal = 1;
  if (stage == "RemoveDeadNodes3" && nextOrdinal < 2) nextOrdinal = 2;
  const size_t ordinal = nextOrdinal++;
  const auto quote = [](const std::string& value) {
    std::string result = "\"";
    for (char character : value) {
      if (character == '\\' || character == '"') result += '\\';
      result += character;
    }
    return result + '"';
  };
  output << "{\"schema\":\"gsim-stage-timing.v1\",\"stage\":" << quote(stage)
         << ",\"pass_instance\":" << quote(instanceStage + "#" + std::to_string(ordinal))
         << ",\"scope\":" << quote(scope) << ",\"clock\":\"steady_clock\",\"wall_s\":"
         << std::setprecision(17) << wallSeconds << ",\"batch_count\":" << globalConfig.CalibrationBatch;
  if (!memberTimes.empty()) {
    output << ",\"native_member_times_s\":[";
    for (size_t index = 0; index < memberTimes.size(); ++index) {
      if (index) output << ',';
      output << memberTimes[index];
    }
    output << ']';
  }
  output << ",\"complete\":true}\n";
  output.flush();
  if (!output) throw std::runtime_error("Cannot finish GSIM stage timing record");
}

static inline bool handleStageBoundary(graph* g, const std::string& name, int& dumpIdx) {
  const auto boundaryEntry = std::chrono::steady_clock::now();
  if (name == "RemoveDeadNodes1" && f32WindowStart) {
    recordStageTiming("F32Window", "window",
                      std::chrono::duration<double>(boundaryEntry - *f32WindowStart).count());
    f32WindowStart.reset();
  }
  const auto timingStart = std::chrono::steady_clock::now();
  static size_t dceOrdinal = 0;
  const bool firstDce = name == "RemoveDeadNodes" && dceOrdinal++ == 0;
  const std::string stage = firstDce ? "RemoveDeadNodes0" : name;
  if (name == "RemoveDeadNodes3" && !globalConfig.StatePortInventoryDirectory.empty())
    writeStatePortInventory(*g, globalConfig.StatePortInventoryDirectory);
  if (!globalConfig.SemanticNodeExchangePath.empty()) {
    const auto& selection = globalConfig.SemanticNodeExchangePass;
    const auto& directory = globalConfig.SemanticNodeExchangePath;
    const auto& hash = globalConfig.NodeEvolutionInputSha256;
    const bool pipeline = selection == "pipeline";
    if (globalConfig.SemanticNodeExchangeMode == "snapshot") {
      const char* point = snapshotPoint(stage);
      if (point || globalConfig.SemanticNodeExchangeStage == stage) {
        SemanticNodeExchange snapshot(*g, point ? directory + "/" + point : directory,
                                      "snapshot", hash, snapshotPass(stage));
        snapshot.finishSnapshot(stage);
      }
    } else {
      if (name == "Init" && (selection == "splitArray" || pipeline)) {
        Assert(globalConfig.StopAfterStage != "Init",
               "SemanticNode trace requires a pass; select snapshot stage Init to stop at Init");
        // The initial graph dump may share the trace's base directory.
        std::filesystem::create_directories(directory);
      }
      if (semanticExchange) {
        semanticExchange->finishPass();
        g->semanticNodeExchange = nullptr;
        semanticExchange.reset();
      }
      if (name == "SplitArray" && (selection == "dce" || pipeline) && !shouldStopAfterStage(name)) {
        SemanticNodeExchangePass bridge{"preparation", "PostSplitPreparation#0", "SplitArray", "InferAllWidth", false};
        preparation = std::make_unique<SemanticNodeExchange>(*g, directory + "/preparation", "preparation", hash, bridge);
      }
      if (name == "InferAllWidth" && preparation) {
        preparation->finishPreparation();
        preparation.reset();
      }
    }
  }
  const std::string dumpName = name == "RemoveDeadNodes3" && !globalConfig.DumpStages.count(name)
      ? "RemoveDeadNodes" : name;
  if (globalConfig.EnableDumpGraph && (shouldDumpStage(dumpName) || (firstDce && shouldDumpStage(stage))))
    g->dump(std::to_string(dumpIdx ++) +
            (firstDce && globalConfig.DumpStages.count(stage) ? stage : dumpName));
  recordStageTiming(stage, "boundary", std::chrono::duration<double>(std::chrono::steady_clock::now() - timingStart).count());
  if (firstDce && globalConfig.StopAfterStage == "RemoveDeadNodes1")
    f32WindowStart = std::chrono::steady_clock::now();
  return shouldStopAfterStage(name) || (firstDce && shouldStopAfterStage(stage));
}


#define FUNC_WRAPPER_INTERNAL(func, name, dumpCond, traceName) \
  do { \
    if (globalConfig.LogLevel > 0 && strlen(name) != 0) { \
      fprintf(stderr, "[GSIM] %s begin\n", name); \
      fflush(stderr); \
    } \
    const std::string_view stageName(name); \
    if (stageName == "ConstantAnalysis") \
      f33WindowStart = std::chrono::steady_clock::now(); \
    if (stageName == "AliasAnalysis" && globalConfig.StopAfterStage == "RemoveDeadNodes3") \
      f34WindowStart = std::chrono::steady_clock::now(); \
    startStageTrace(g, traceName); \
    struct timeval start = getTime(); \
    batchReady(name); \
    recordStageEvent(name, "start"); \
    const auto monotonicStart = std::chrono::steady_clock::now(); \
    func; \
    const auto monotonicEnd = std::chrono::steady_clock::now(); \
    if (stageName == "RemoveDeadNodes2" && f33WindowStart) { \
      recordStageTiming("F33Window", "window", \
                        std::chrono::duration<double>(monotonicEnd - *f33WindowStart).count()); \
      f33WindowStart.reset(); \
    } \
    if (stageName == "RemoveDeadNodes3" && f34WindowStart) { \
      recordStageTiming("F34Window", "window", \
                        std::chrono::duration<double>(monotonicEnd - *f34WindowStart).count()); \
      f34WindowStart.reset(); \
    } \
    recordStageEvent(name, "end", std::chrono::duration<double>(monotonicEnd - monotonicStart).count()); \
    batchFinished(name, std::chrono::duration<double>(monotonicEnd - monotonicStart).count()); \
    struct timeval end = getTime(); \
    const char* label = strlen(name) ? name : "{" #func "}"; \
    showTime(label, start, end); \
    recordStageTiming(label, "pass", std::chrono::duration<double>(monotonicEnd - monotonicStart).count()); \
    if (globalConfig.LogLevel > 0 && strlen(name) != 0) { \
      fprintf(stderr, "[GSIM] %s done\n", name); \
      fflush(stderr); \
    } \
    if (dumpCond && handleStageBoundary(g, name, dumpIdx)) return 0; \
  } while(0)

#define FUNC_TIMER(func)         FUNC_WRAPPER_INTERNAL(func, "", false, "")
#define FUNC_TRACED_TIMER(func, name) FUNC_WRAPPER_INTERNAL(func, "", false, name)
#define FUNC_WRAPPER(func, name) FUNC_WRAPPER_INTERNAL(func, name, true, name)

static void printVersionBrief() {
  std::cout << "GSIM " << GSIM_VERSION << "\n";
}

static void printVersionDetail() {
  std::cout << "GSIM " << GSIM_VERSION << "\n"
            << "Build Date: " << GSIM_BUILD_DATE << "\n"
            << "Build CXX: " << GSIM_CXX_VERSION << "\n";
}

static void printUsage(const char* ProgName) {
  printVersionBrief();
  std::cout << "Usage: " << ProgName << " [options] <input file>\n"
            << "Options:\n"
            << "  -h, --help                       Display this help message and exit.\n"
            << "  -v, --version                    Display version/build information and exit.\n"
            << "      --dump                       Enable dumping of the graph.\n"
            << "      --dir=[dir]                  Specify the output directory.\n"
            << "      --supernode-max-size=[num]   Specify the maximum size of a superNode.\n"
            << "      --cpp-max-size-KB=[num]      Specify the maximum size (approximate) of a generated C++ file.\n"
            << "      --sep-mod=[str]              Specify the seperator for submodule (default: $).\n"
            << "      --sep-aggr=[str]             Specify the seperator for aggregate member (default: $$).\n"
            << "      --when-size=[num]            Bound for merging nested when blocks (default: 5).\n"
            << "      --when2mux-bound=[num]       Bound for converting when to mux (default: 2).\n"
            << "      --log-level=[0|1|2]          Verbosity for additional logs.\n"
            << "      --dump-json                  Dump graphs in JSON (disable dot unless --dump-dot is also set).\n"
            << "      --dump-dot                   Dump graphs in DOT (disable json unless --dump-json is also set).\n"
            << "      --dump-stats-json            Dump compact graph/node/expnode statistics in JSON.\n"
            << "      --dump-stages=a,b,c          Dump only the listed stages (e.g., Init,TopoSort,AliasAnalysis).\n"
            << "      --stop-after-stage=[name]    Stop after the named stage boundary.\n"
            << "      --dump-assign-tree           Include assignTree structure in JSON dump (can be large).\n"
            << "      --dump-const-status          Dump per-node constant-analysis status before removing constants.\n"
            << "      --dump-split-array-map=PATH Dump original array Nodes to their split members.\n"
            << "      --trace-node-evolution=PATH Trace native splitArray decisions and source geometry as JSONL.\n"
            << "      --trace-alias-analysis=PATH Trace AliasAnalysis native node migrations as JSONL.\n"
            << "      --trace-partition=PATH      Trace graphPartition decisions and membership as TSV.\n"
            << "      --structure-stats=DIR       Export partition counts and final graph membership/dependencies.\n"
            << "      --trace-init-sources=DIR    Record FIRRTL origins and assignments for the pipeline's Init inventory.\n"
            << "      --trace-input-sha256=SHA256 Caller-verified FIRRTL identity for evolution trace.\n"
            << "      --semantic-node-exchange=DIR Native public SemanticNode TSV export directory.\n"
            << "      --semantic-node-exchange-mode=MODE trace (default) or snapshot (Node and edge tables).\n"
            << "      --semantic-node-exchange-stage=STAGE Snapshot: Init, SplitArray (default), DetectLoop, TopoSort, InferAllWidth, RemoveDeadNodes0, ExprOpt, UsedBits, SplitNodes, AfterSplitNodes, RemoveDeadNodes1, ConstantAnalysis, RemoveDeadNodes2, AliasAnalysis, PatternDetect, CommonExpr, RemoveDeadNodes3; F32 writes P0-P4; F33 writes Q0-Q2; F34 writes R0-R4; F34R0 writes R0; F34Alias writes R0-R1.\n"
            << "      --semantic-node-exchange-pass=PASS Trace: splitArray (default), dce, pipeline, pipeline-from-PASS, or a native pass stage.\n"
            << "      --semantic-node-exchange-rhs=FILE Export only RHS signatures, for FILE names plus direct sources (empty argument selects all).\n"
            << "      --state-port-inventory=DIR   Export live R4 state declarations and native action evidence.\n"
            << "      --timing-output=PATH        Write monotonic pass/boundary wall-time JSONL.\n"
            << "      --stage-events=PATH         Append flushed native F33 or F34 start/end events.\n"
            << "      --run-id=ID                 Required identity when stage events are enabled.\n"
            << "      --f33-batch=N               Calibrate N independent fresh graphs (1..256).\n"
            << "      --f34-batch=N               Calibrate the F34 window on N independent fresh graphs (1..256).\n"
            << "      --dump-expressions=KINDS     Write faithful expression JSONL sidecars for source kinds.\n"
            << "      --dump-expression-ids=PATH  Add newline-separated physical seed IDs.\n"
            << "      --dump-expression-closure=MODE  none, combinational (default), source-cuts, or transitive.\n"
            << "      --dump-expression-max-nodes=N   Sidecar node cap (default: 2000000).\n"
            ;
}

static char* parseCommandLine(int argc, char** argv) {
  if (argc <= 1) {
    printUsage(argv[0]);
    std::cout.flush();
    fflush(nullptr);
    _exit(EXIT_SUCCESS); // avoid running atexit/destructors which crash in full-static
  }

  enum LongOptionIndex {
    OPT_HELP = 0,
    OPT_VERSION,
    OPT_DUMP,
    OPT_DIR,
    OPT_SUPER_MAX,
    OPT_CPP_MAX,
    OPT_SEP_MOD,
    OPT_SEP_AGGR,
    OPT_WHEN_SIZE,
    OPT_WHEN2MUX,
    OPT_LOG_LEVEL,
    OPT_DUMP_JSON,
    OPT_DUMP_DOT,
    OPT_DUMP_STATS_JSON,
    OPT_DUMP_STAGES,
    OPT_STOP_AFTER_STAGE,
    OPT_DUMP_ASSIGN_TREE,
    OPT_DUMP_CONST_STATUS,
    OPT_DUMP_SPLIT_ARRAY_MAP,
    OPT_TRACE_NODE_EVOLUTION,
    OPT_TRACE_ALIAS_ANALYSIS,
    OPT_TRACE_PARTITION,
    OPT_STRUCTURE_STATS,
    OPT_TRACE_INIT_SOURCES,
    OPT_TRACE_INPUT_SHA256,
    OPT_DUMP_EXPRESSIONS,
    OPT_DUMP_EXPRESSION_IDS,
    OPT_DUMP_EXPRESSION_CLOSURE,
    OPT_DUMP_EXPRESSION_MAX_NODES,
    OPT_SEMANTIC_NODE_EXCHANGE,
    OPT_SEMANTIC_NODE_EXCHANGE_MODE,
    OPT_SEMANTIC_NODE_EXCHANGE_STAGE,
    OPT_SEMANTIC_NODE_EXCHANGE_PASS,
    OPT_SEMANTIC_NODE_EXCHANGE_RHS,
    OPT_STATE_PORT_INVENTORY,
    OPT_TIMING_OUTPUT,
    OPT_STAGE_EVENTS,
    OPT_RUN_ID,
    OPT_F33_BATCH,
    OPT_F34_BATCH,
  };

  const struct option Table[] = {
      {"help", no_argument, nullptr, 'h'},
      {"version", no_argument, nullptr, 'v'},
      {"dump", no_argument, nullptr, 'd'},
      {"dir", required_argument, nullptr, 0},
      {"supernode-max-size", required_argument, nullptr, 0},
      {"cpp-max-size-KB", required_argument, nullptr, 0},
      {"sep-mod", required_argument, nullptr, 0},
      {"sep-aggr", required_argument, nullptr, 0},
      {"when-size", required_argument, nullptr, 0},
      {"when2mux-bound", required_argument, nullptr, 0},
      {"log-level", required_argument, nullptr, 0},
      {"dump-json", no_argument, nullptr, 0},
      {"dump-dot", no_argument, nullptr, 0},
      {"dump-stats-json", no_argument, nullptr, 0},
      {"dump-stages", required_argument, nullptr, 0},
      {"stop-after-stage", required_argument, nullptr, 0},
      {"dump-assign-tree", no_argument, nullptr, 0},
      {"dump-const-status", no_argument, nullptr, 0},
      {"dump-split-array-map", required_argument, nullptr, 0},
      {"trace-node-evolution", required_argument, nullptr, 0},
      {"trace-alias-analysis", required_argument, nullptr, 0},
      {"trace-partition", required_argument, nullptr, 0},
      {"structure-stats", required_argument, nullptr, 0},
      {"trace-init-sources", required_argument, nullptr, 0},
      {"trace-input-sha256", required_argument, nullptr, 0},
      {"dump-expressions", required_argument, nullptr, 0},
      {"dump-expression-ids", required_argument, nullptr, 0},
      {"dump-expression-closure", required_argument, nullptr, 0},
      {"dump-expression-max-nodes", required_argument, nullptr, 0},
      {"semantic-node-exchange", required_argument, nullptr, 0},
      {"semantic-node-exchange-mode", required_argument, nullptr, 0},
      {"semantic-node-exchange-stage", required_argument, nullptr, 0},
      {"semantic-node-exchange-pass", required_argument, nullptr, 0},
      {"semantic-node-exchange-rhs", required_argument, nullptr, 0},
      {"state-port-inventory", required_argument, nullptr, 0},
      {"timing-output", required_argument, nullptr, 0},
      {"stage-events", required_argument, nullptr, 0},
      {"run-id", required_argument, nullptr, 0},
      {"f33-batch", required_argument, nullptr, 0},
      {"f34-batch", required_argument, nullptr, 0},
      {nullptr, no_argument, nullptr, 0},
  };

  bool explicitJson = false;
  bool explicitDot = false;
  bool calibrationSpecified = false;
  int Option{0};
  int option_index;
  while ((Option = getopt_long(argc, argv, "-hv", Table, &option_index)) != -1) {
    switch (Option) {
      case 0: switch (option_index) {
                case OPT_DUMP:
                  globalConfig.EnableDumpGraph = true;
                  globalConfig.DumpGraphDot = true;
                  globalConfig.DumpGraphJson = true;
                  explicitJson = explicitDot = false;
                  break;
                case OPT_DIR: globalConfig.OutputDir = optarg; break;
                case OPT_SUPER_MAX: sscanf(optarg, "%d", &globalConfig.SuperNodeMaxSize); break;
                case OPT_CPP_MAX: sscanf(optarg, "%d", &globalConfig.cppMaxSizeKB); break;
                case OPT_SEP_MOD: globalConfig.sep_module = optarg; break;
                case OPT_SEP_AGGR: globalConfig.sep_aggr = optarg; break;
                case OPT_WHEN_SIZE: sscanf(optarg, "%d", &globalConfig.MergeWhenSize); break;
                case OPT_WHEN2MUX: sscanf(optarg, "%d", &globalConfig.When2muxBound); break;
                case OPT_LOG_LEVEL: sscanf(optarg, "%d", &globalConfig.LogLevel); break;
                case OPT_DUMP_JSON:
                  if (explicitDot) {
                    fprintf(stderr, "Error: --dump-json and --dump-dot cannot be used together.\n");
                    printUsage(argv[0]);
                    std::cout.flush();
                    fflush(nullptr);
                    _exit(EXIT_FAILURE);
                  }
                  globalConfig.EnableDumpGraph = true;
                  globalConfig.DumpGraphJson = true;
                  explicitJson = true;
                  globalConfig.DumpGraphDot = false;
                  break;
                case OPT_DUMP_DOT:
                  if (explicitJson) {
                    fprintf(stderr, "Error: --dump-json and --dump-dot cannot be used together.\n");
                    printUsage(argv[0]);
                    std::cout.flush();
                    fflush(nullptr);
                    _exit(EXIT_FAILURE);
                  }
                  globalConfig.EnableDumpGraph = true;
                  globalConfig.DumpGraphDot = true;
                  explicitDot = true;
                  globalConfig.DumpGraphJson = false;
                  break;
                case OPT_DUMP_STAGES:
                  globalConfig.EnableDumpGraph = true;
                  globalConfig.DumpStages = parseStageList(optarg);
                  break;
                case OPT_DUMP_STATS_JSON:
                  globalConfig.EnableDumpGraph = true;
                  globalConfig.DumpGraphStats = true;
                  break;
                case OPT_STOP_AFTER_STAGE:
                  globalConfig.StopAfterStage = optarg;
                  break;
                case OPT_DUMP_ASSIGN_TREE:
                  globalConfig.DumpAssignTree = true;
                  break;
                case OPT_DUMP_CONST_STATUS:
                  globalConfig.DumpConstStatus = true;
                  break;
                case OPT_DUMP_SPLIT_ARRAY_MAP:
                  globalConfig.SplitArrayMapPath = optarg;
                  break;
                case OPT_TRACE_NODE_EVOLUTION:
                  if (optarg[0] == '\0') {
                    fprintf(stderr, "Error: node evolution trace path must not be empty\n");
                    exit(EXIT_FAILURE);
                  }
                  globalConfig.NodeEvolutionTracePath = optarg;
                  break;
                case OPT_TRACE_ALIAS_ANALYSIS:
                  if (optarg[0] == '\0') {
                    fprintf(stderr, "Error: AliasAnalysis trace path must not be empty\n");
                    exit(EXIT_FAILURE);
                  }
                  globalConfig.AliasAnalysisTracePath = optarg;
                  break;
                case OPT_TRACE_PARTITION:
                  Assert(optarg[0] != '\0', "Partition trace path must not be empty");
                  globalConfig.PartitionTracePath = optarg;
                  break;
                case OPT_STRUCTURE_STATS:
                  Assert(optarg[0] != '\0', "Structure stats directory must not be empty");
                  globalConfig.StructureStatsDirectory = optarg;
                  break;
                case OPT_TRACE_INIT_SOURCES:
                  Assert(optarg[0] != '\0', "Init source trace directory must not be empty");
                  globalConfig.InitSourceTraceDirectory = optarg;
                  break;
                case OPT_TRACE_INPUT_SHA256: {
                  const std::string digest(optarg);
                  if (digest.size() != 64 || digest.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) {
                    fprintf(stderr, "Error: trace input SHA256 must have 64 hexadecimal characters\n");
                    exit(EXIT_FAILURE);
                  }
                  globalConfig.NodeEvolutionInputSha256 = digest;
                  break;
                }
                case OPT_DUMP_EXPRESSIONS:
                  globalConfig.EnableDumpGraph = globalConfig.DumpExpressions = true;
                  globalConfig.ExpressionKinds = parseStageList(optarg);
                  for (const auto& kind : globalConfig.ExpressionKinds) {
                    Assert(kind == "when-condition" || kind == "memory-read-address",
                           "unsupported expression source kind %s", kind.c_str());
                  }
                  break;
                case OPT_DUMP_EXPRESSION_IDS:
                  globalConfig.EnableDumpGraph = globalConfig.DumpExpressions = true;
                  globalConfig.ExpressionIdPath = optarg;
                  break;
                case OPT_DUMP_EXPRESSION_CLOSURE:
                  globalConfig.ExpressionClosure = optarg;
                  Assert(globalConfig.ExpressionClosure == "none" ||
                         globalConfig.ExpressionClosure == "combinational" ||
                         globalConfig.ExpressionClosure == "source-cuts" ||
                         globalConfig.ExpressionClosure == "transitive",
                         "unsupported expression closure %s", optarg);
                  break;
                case OPT_DUMP_EXPRESSION_MAX_NODES: {
                  char* end = nullptr;
                  const unsigned long long limit = strtoull(optarg, &end, 10);
                  Assert(end && *end == '\0' && limit > 0 && optarg[0] != '-',
                         "invalid expression node limit %s", optarg);
                  globalConfig.ExpressionMaxNodes = limit;
                  break;
                }
                case OPT_SEMANTIC_NODE_EXCHANGE:
                  Assert(optarg[0] != '\0', "SemanticNode exchange directory must not be empty");
                  globalConfig.SemanticNodeExchangePath = optarg;
                  break;
                case OPT_SEMANTIC_NODE_EXCHANGE_MODE:
                  globalConfig.SemanticNodeExchangeMode = optarg;
                  Assert(globalConfig.SemanticNodeExchangeMode == "trace" ||
                         globalConfig.SemanticNodeExchangeMode == "snapshot", "Invalid SemanticNode exchange mode %s", optarg);
                  break;
                case OPT_SEMANTIC_NODE_EXCHANGE_STAGE:
                  globalConfig.SemanticNodeExchangeStage = optarg;
                  Assert(globalConfig.SemanticNodeExchangeStage == "Init" ||
                         findTracePass(globalConfig.SemanticNodeExchangeStage) ||
                         globalConfig.SemanticNodeExchangeStage == "AfterSplitNodes" ||
                         globalConfig.SemanticNodeExchangeStage == "RemoveDeadNodes1" ||
                         globalConfig.SemanticNodeExchangeStage == "ConstantAnalysis" ||
                         globalConfig.SemanticNodeExchangeStage == "RemoveDeadNodes2" ||
                         passIndex(f34Passes.data(), f34Passes.size(), globalConfig.SemanticNodeExchangeStage) >= 0 ||
                         globalConfig.SemanticNodeExchangeStage == "F34" ||
                         globalConfig.SemanticNodeExchangeStage == "F34R0" ||
                         globalConfig.SemanticNodeExchangeStage == "F34Alias" ||
                         globalConfig.SemanticNodeExchangeStage == "F33" ||
                         globalConfig.SemanticNodeExchangeStage == "F32", "Invalid SemanticNode exchange stage %s", optarg);
                  break;
                case OPT_SEMANTIC_NODE_EXCHANGE_PASS: {
                  globalConfig.SemanticNodeExchangePass = optarg;
                  const std::string_view selector(optarg);
                  constexpr std::string_view resumePrefix = "pipeline-from-";
                  const bool resume = selector.substr(0, resumePrefix.size()) == resumePrefix &&
                      findTracePass(selector.substr(resumePrefix.size()));
                  Assert(globalConfig.SemanticNodeExchangePass == "splitArray" ||
                         findTracePass(globalConfig.SemanticNodeExchangePass) ||
                         globalConfig.SemanticNodeExchangePass == "RemoveDeadNodes3" ||
                         globalConfig.SemanticNodeExchangePass == "dce-3" ||
                         globalConfig.SemanticNodeExchangePass == "pipeline" || resume,
                         "Invalid SemanticNode exchange pass %s", optarg);
                  break;
                }
                case OPT_SEMANTIC_NODE_EXCHANGE_RHS:
                  globalConfig.SemanticNodeExchangeRhs = *optarg ? optarg : "-";
                  break;
                case OPT_STATE_PORT_INVENTORY:
                  Assert(optarg[0] != '\0', "State/action inventory directory must not be empty");
                  globalConfig.StatePortInventoryDirectory = optarg;
                  break;
                case OPT_TIMING_OUTPUT:
                  Assert(optarg[0] != '\0', "Stage timing output path must not be empty");
                  globalConfig.TimingOutput = optarg;
                  break;
                case OPT_STAGE_EVENTS:
                  Assert(optarg[0] != '\0', "Stage events path must not be empty");
                  globalConfig.StageEvents = optarg;
                  break;
                case OPT_RUN_ID:
                  Assert(optarg[0] != '\0', "Run identity must not be empty");
                  globalConfig.RunId = optarg;
                  break;
                case OPT_F33_BATCH:
                case OPT_F34_BATCH: {
                  Assert(!calibrationSpecified, "Specify at most one calibration batch");
                  calibrationSpecified = true;
                  char* end = nullptr;
                  const unsigned long count = strtoul(optarg, &end, 10);
                  Assert(end && *end == '\0' && count >= 1 && count <= 256,
                         "Calibration batch must be between 1 and 256");
                  globalConfig.CalibrationBatch = count;
                  globalConfig.F34Calibration = option_index == OPT_F34_BATCH;
                  break;
                }
                default: printUsage(argv[0]); std::cout.flush(); fflush(nullptr); _exit(EXIT_SUCCESS);
              }
              break;
      case 1: return optarg; // InputFileName
      case 'd':
        globalConfig.EnableDumpGraph = true;
        globalConfig.DumpGraphDot = true;
        globalConfig.DumpGraphJson = true;
        break;
      case 'v':
        printVersionDetail();
        std::cout.flush();
        fflush(nullptr);
        _exit(EXIT_SUCCESS);
      case 'h':
      default: {
        printUsage(argv[0]);
        std::cout.flush();
        fflush(nullptr);
        _exit(EXIT_SUCCESS);
      }
    }
  }
  assert(0);
}

static char* readFile(const char *InputFileName, size_t &size, size_t &mapSize) {
  int fd = open(InputFileName, O_RDONLY);
  assert(fd != -1);
  struct stat sb;
  int ret = fstat(fd, &sb);
  assert(ret != -1);
  size = sb.st_size + 1;
  mapSize = (size + 4095) & ~4095L;
  char *buf = (char *)mmap(NULL, mapSize, PROT_READ | PROT_WRITE, MAP_PRIVATE, fd, 0);
  assert(buf != (void *)-1);
  buf[size - 1] = '\0';
  close(fd);
  return buf;
}

// Each fork constructs a new graph, avoiding GSIM's process-global parse and
// analysis caches being shared between independent calibration members.
static std::optional<int> runCalibrationBatch() {
  const bool f34 = globalConfig.F34Calibration;
  const auto* passes = f34 ? f34Passes.data() : f33Passes.data();
  const size_t count = f34 ? f34Passes.size() : f33Passes.size();
  if (globalConfig.CalibrationBatch == 1 && !f34) return {};
  Assert(globalConfig.StopAfterStage == passes[count - 1].stage,
         "Calibration batch must stop at %s", passes[count - 1].stage);
  if (globalConfig.CalibrationBatch == 1) return {};
  const auto prefixStart = std::chrono::steady_clock::now();
  struct Channel { int commands, responses; };
  std::vector<Channel> channels;
  std::vector<pid_t> children;
  for (unsigned index = 0; index < globalConfig.CalibrationBatch; ++index) {
    int toChild[2], fromChild[2];
    if (pipe(toChild)) throw std::runtime_error("Cannot create calibration command pipe");
    if (pipe(fromChild)) {
      close(toChild[0]); close(toChild[1]);
      throw std::runtime_error("Cannot create calibration response pipe");
    }
    const auto child = fork();
    if (child < 0) {
      close(toChild[0]); close(toChild[1]);
      close(fromChild[0]); close(fromChild[1]);
      throw std::runtime_error("Cannot create calibration batch worker");
    }
    if (child == 0) {
      close(toChild[1]);
      close(fromChild[0]);
      for (const auto channel : channels) {
        close(channel.commands);
        close(channel.responses);
      }
      batchRead = toChild[0];
      batchWrite = fromChild[1];
      globalConfig.StageEvents.clear();
      globalConfig.TimingOutput.clear();
      if (index) {
        globalConfig.SemanticNodeExchangePath.clear();
        globalConfig.AliasAnalysisTracePath.clear();
        globalConfig.EnableDumpGraph = false;
        const int sink = open("/dev/null", O_WRONLY);
        if (sink >= 0) { dup2(sink, STDOUT_FILENO); dup2(sink, STDERR_FILENO); close(sink); }
      }
      return {};
    }
    close(toChild[0]);
    close(fromChild[1]);
    children.push_back(child);
    channels.push_back({toChild[1], fromChild[0]});
  }
  for (size_t phase = 0; phase < count; ++phase) {
    const auto* stage = passes[phase].stage;
    for (const auto channel : channels) {
      char token;
      transferBatch(channel.responses, &token, 1, false);
      if (token != '0' + static_cast<int>(phase)) throw std::runtime_error("Wrong calibration pass occurrence");
    }
    if (phase == 0)
      recordStageTiming(f34 ? "F34BatchPrefix" : "F33BatchPrefix", "prefix",
          std::chrono::duration<double>(std::chrono::steady_clock::now() - prefixStart).count());
    std::vector<double> memberTimes;
    memberTimes.reserve(channels.size());
    recordStageEvent(stage, "start");
    const auto started = std::chrono::steady_clock::now();
    for (const auto channel : channels) {
      char token = 'G';
      transferBatch(channel.commands, &token, 1, true);
      double memberSeconds;
      transferBatch(channel.responses, &memberSeconds, sizeof(memberSeconds), false);
      if (!(memberSeconds > 0)) throw std::runtime_error("Invalid calibration member timer");
      memberTimes.push_back(memberSeconds);
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    recordStageEvent(stage, "end", seconds);
    if (f34) recordStageTiming(stage, "pass", seconds, memberTimes);
    else recordStageTiming(stage, "pass", seconds);
    for (const auto channel : channels) {
      char token = 'S';
      transferBatch(channel.commands, &token, 1, true);
    }
  }
  int result = 0;
  for (size_t index = 0; index < children.size(); ++index) {
    int status;
    if (waitpid(children[index], &status, 0) < 0 || !WIFEXITED(status) || WEXITSTATUS(status)) result = 1;
    close(channels[index].commands);
    close(channels[index].responses);
  }
  return result;
}

/**
 * @brief main function.
 *
 * @param argc arg count.
 * @param argv arg value string.
 * @return exit state.
 */
int main(int argc, char** argv) {
  TIMER_START(total);
  graph* g = NULL;
  static int dumpIdx = 0;
  const char *InputFileName = parseCommandLine(argc, argv);
  Assert(globalConfig.StageEvents.empty() || !globalConfig.RunId.empty(),
         "Stage events require --run-id");
  if (!globalConfig.InitSourceTraceDirectory.empty()) {
    Assert(globalConfig.SemanticNodeExchangePass == "pipeline" &&
               globalConfig.SemanticNodeExchangeMode == "trace" &&
               !globalConfig.SemanticNodeExchangePath.empty() &&
               !globalConfig.NodeEvolutionInputSha256.empty() &&
               globalConfig.StopAfterStage != "Init" && globalConfig.CalibrationBatch == 1,
           "Init source trace requires a single traced pipeline and an input SHA256");
    std::filesystem::create_directories(globalConfig.InitSourceTraceDirectory);
  }
  if (globalConfig.SemanticNodeExchangeStage == "F32") {
    Assert(globalConfig.SemanticNodeExchangeMode == "snapshot" &&
           !globalConfig.SemanticNodeExchangePath.empty(),
           "F32 capture requires snapshot mode and an exchange directory");
    Assert(globalConfig.StopAfterStage.empty() || globalConfig.StopAfterStage == "RemoveDeadNodes1",
           "F32 capture must stop at RemoveDeadNodes1");
    globalConfig.StopAfterStage = "RemoveDeadNodes1";
  }
  if (globalConfig.SemanticNodeExchangeStage == "F33") {
    Assert(globalConfig.SemanticNodeExchangeMode == "snapshot" &&
           !globalConfig.SemanticNodeExchangePath.empty(),
           "F33 capture requires snapshot mode and an exchange directory");
    Assert(globalConfig.StopAfterStage.empty() || globalConfig.StopAfterStage == "RemoveDeadNodes2",
           "F33 capture must stop at RemoveDeadNodes2");
    globalConfig.StopAfterStage = "RemoveDeadNodes2";
  }
  const auto& snapshotStage = globalConfig.SemanticNodeExchangeStage;
  if (snapshotStage == "F34" || snapshotStage == "F34R0" || snapshotStage == "F34Alias") {
    const char* boundary = "RemoveDeadNodes3";
    if (snapshotStage == "F34R0") boundary = "RemoveDeadNodes2";
    if (snapshotStage == "F34Alias") boundary = "AliasAnalysis";
    Assert(globalConfig.SemanticNodeExchangeMode == "snapshot" && !globalConfig.SemanticNodeExchangePath.empty(),
           "F34 capture requires snapshot mode and an exchange directory");
    Assert(globalConfig.StopAfterStage.empty() || globalConfig.StopAfterStage == boundary,
           "F34 capture must stop at %s", boundary);
    globalConfig.StopAfterStage = boundary;
  }
  if (const auto result = runCalibrationBatch()) return *result;

  size_t size = 0, mapSize = 0;
  char *strbuf;
  FUNC_TIMER(strbuf = readFile(InputFileName, size, mapSize));

  PNode* globalRoot;
  FUNC_TIMER(globalRoot= parseFIR(strbuf));
  munmap(strbuf, mapSize);

  FUNC_WRAPPER(g = AST2Graph(globalRoot), "Init");
  if (!globalConfig.InitSourceTraceDirectory.empty())
    writeInitSourceScopes(*g, globalConfig.InitSourceTraceDirectory);

  FUNC_TRACED_TIMER(g->splitArray(), "SplitArray");
  if (handleStageBoundary(g, "SplitArray", dumpIdx)) return 0;

  FUNC_TRACED_TIMER(g->detectLoop(), "DetectLoop");
  if (handleStageBoundary(g, "DetectLoop", dumpIdx)) return 0;

  FUNC_WRAPPER(g->topoSort(), "TopoSort");

  FUNC_TRACED_TIMER(g->inferAllWidth(), "InferAllWidth");
  if (handleStageBoundary(g, "InferAllWidth", dumpIdx)) return 0;

  FUNC_WRAPPER(g->removeDeadNodes(), "RemoveDeadNodes");

  FUNC_WRAPPER(g->exprOpt(), "ExprOpt");

  FUNC_TRACED_TIMER(g->usedBits(), "UsedBits");
  if (handleStageBoundary(g, "UsedBits", dumpIdx)) return 0;

  FUNC_TRACED_TIMER(g->splitNodes(), "SplitNodes");
  if (handleStageBoundary(g, "SplitNodes", dumpIdx)) return 0;

  if (handleStageBoundary(g, "AfterSplitNodes", dumpIdx)) return 0;

  FUNC_WRAPPER(g->removeDeadNodes(), "RemoveDeadNodes1");

  FUNC_WRAPPER(g->constantAnalysis(), "ConstantAnalysis");

  FUNC_WRAPPER(g->removeDeadNodes(), "RemoveDeadNodes2");

  FUNC_WRAPPER(g->aliasAnalysis(), "AliasAnalysis");

  FUNC_WRAPPER(g->patternDetect(), "PatternDetect");

  FUNC_WRAPPER(g->commonExpr(), "CommonExpr");

  FUNC_WRAPPER(g->removeDeadNodes(), "RemoveDeadNodes3");

  FUNC_WRAPPER(g->graphPartition(), "graphPartition");

  FUNC_WRAPPER(g->replicationOpt(), "Replication");
  recordStructurePhase(*g, "Replication");

  // FUNC_WRAPPER(g->mergeRegister(), "MergeRegister");

  // FUNC_WRAPPER(g->constructRegs(), "ConstructRegs");
  FUNC_TIMER(g->generateStmtTree());
  recordStructurePhase(*g, "GenerateStmtTree");
  if (handleStageBoundary(g, "GenerateStmtTree", dumpIdx)) return 0;

  FUNC_TIMER(g->instsGenerator());
  recordStructurePhase(*g, "InstsGenerator");
  if (handleStageBoundary(g, "InstsGenerator", dumpIdx)) return 0;

  FUNC_WRAPPER(g->cppEmitter(), "Final");

  TIMER_END(total);

  return 0;
}
