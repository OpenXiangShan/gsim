/**
 * @file main.cpp
 * @brief start entry
 */

#include <stdio.h>

#include "common.h"
#include "graph.h"
#include "SemanticNodeExchange.h"
#include <chrono>
#include <iomanip>
#include <optional>
#include <stdexcept>

#include <sstream>
#include <getopt.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>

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

static SemanticNodeExchangePass snapshotPass(const std::string& stage) {
  if (stage == "InferAllWidth" || stage == "RemoveDeadNodes0")
    return {"removeDeadNodes", "RemoveDeadNodes#0", "InferAllWidth", "RemoveDeadNodes0", true};
  if (stage == "ExprOpt") return {"exprOpt", "ExprOpt#0", "RemoveDeadNodes0", stage, false};
  if (stage == "UsedBits") return {"usedBits", "UsedBits#0", "ExprOpt", stage, false};
  if (stage == "SplitNodes" || stage == "AfterSplitNodes")
    return {"splitNodes", "SplitNodes#0", "UsedBits", stage, false};
  if (stage == "RemoveDeadNodes1")
    return {"removeDeadNodes", "RemoveDeadNodes1#0", "SplitNodes", stage, true};
  return {};
}

static void recordStageTiming(std::string stage, const char* scope, double wallSeconds) {
  if (globalConfig.TimingOutput.empty()) return;
  if (stage == "{g->splitArray()}") stage = "SplitArray";
  else if (stage == "{g->detectLoop()}") stage = "DetectLoop";
  else if (stage == "{g->inferAllWidth()}") stage = "InferAllWidth";
  static std::ofstream output(globalConfig.TimingOutput);
  static std::map<std::pair<std::string, std::string>, size_t> instances;
  if (!output) throw std::runtime_error("Cannot write GSIM stage timings");
  const std::string instanceStage = stage == "RemoveDeadNodes0" ? "RemoveDeadNodes" : stage;
  const size_t ordinal = instances[{instanceStage, scope}]++;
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
         << std::setprecision(17) << wallSeconds << ",\"complete\":true}\n";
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
  static std::unique_ptr<SemanticNodeExchange> semanticExchange;
  static std::unique_ptr<SemanticNodeExchange> preparation;
  static size_t dceOrdinal = 0;
  const bool firstDce = name == "RemoveDeadNodes" && dceOrdinal++ == 0;
  const std::string stage = firstDce ? "RemoveDeadNodes0" : name;
  if (!globalConfig.SemanticNodeExchangePath.empty()) {
    const auto& selection = globalConfig.SemanticNodeExchangePass;
    const auto& directory = globalConfig.SemanticNodeExchangePath;
    const auto& hash = globalConfig.NodeEvolutionInputSha256;
    const bool pipeline = selection == "pipeline";
    if (globalConfig.SemanticNodeExchangeMode == "snapshot") {
      const bool postDce = globalConfig.SemanticNodeExchangeStage == "F32";
      const char* point = postDce ? postDceSnapshotPoint(stage) : nullptr;
      if (point || globalConfig.SemanticNodeExchangeStage == stage) {
        SemanticNodeExchange snapshot(*g, point ? directory + "/" + point : directory,
                                      "snapshot", hash, snapshotPass(stage));
        snapshot.finishSnapshot(stage);
      }
    } else {
      if (name == "Init" && (selection == "splitArray" || pipeline)) {
        Assert(globalConfig.StopAfterStage != "Init",
               "SemanticNode trace requires a pass; select snapshot stage Init to stop at Init");
        semanticExchange = std::make_unique<SemanticNodeExchange>(*g,
            pipeline ? directory + "/split" : directory, "trace", hash);
        g->semanticNodeExchange = semanticExchange.get();
      }
      if (name == "SplitArray") {
        if (semanticExchange) {
          semanticExchange->finishPass();
          g->semanticNodeExchange = nullptr;
          semanticExchange.reset();
        }
        if (selection == "dce" || pipeline) {
          SemanticNodeExchangePass bridge{"preparation", "PostSplitPreparation#0", "SplitArray", "InferAllWidth", false};
          preparation = std::make_unique<SemanticNodeExchange>(*g, directory + "/preparation", "preparation", hash, bridge);
        }
      }
      if (name == "InferAllWidth" && preparation) {
        preparation->finishPreparation();
        preparation.reset();
        SemanticNodeExchangePass dce{"removeDeadNodes", "RemoveDeadNodes#0", "InferAllWidth", "RemoveDeadNodes0", true};
        semanticExchange = std::make_unique<SemanticNodeExchange>(*g,
            pipeline ? directory + "/dce" : directory, "trace", hash, dce);
        g->semanticNodeExchange = semanticExchange.get();
      }
      if (firstDce && semanticExchange && (selection == "dce" || pipeline)) {
        semanticExchange->finishPass();
        g->semanticNodeExchange = nullptr;
        semanticExchange.reset();
      }
    }
  }
  if (globalConfig.EnableDumpGraph && (shouldDumpStage(name) || (firstDce && shouldDumpStage(stage))))
    g->dump(std::to_string(dumpIdx ++) +
            (firstDce && globalConfig.DumpStages.count(stage) ? stage : name));
  recordStageTiming(stage, "boundary", std::chrono::duration<double>(std::chrono::steady_clock::now() - timingStart).count());
  if (firstDce && globalConfig.StopAfterStage == "RemoveDeadNodes1")
    f32WindowStart = std::chrono::steady_clock::now();
  return shouldStopAfterStage(name) || (firstDce && shouldStopAfterStage(stage));
}


#define FUNC_WRAPPER_INTERNAL(func, name, dumpCond) \
  do { \
    if (globalConfig.LogLevel > 0 && strlen(name) != 0) { \
      fprintf(stderr, "[GSIM] %s begin\n", name); \
      fflush(stderr); \
    } \
    struct timeval start = getTime(); \
    const auto monotonicStart = std::chrono::steady_clock::now(); \
    func; \
    const auto monotonicEnd = std::chrono::steady_clock::now(); \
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

#define FUNC_TIMER(func)         FUNC_WRAPPER_INTERNAL(func, "", false)
#define FUNC_WRAPPER(func, name) FUNC_WRAPPER_INTERNAL(func, name, true)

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
            << "      --trace-input-sha256=SHA256 Caller-verified FIRRTL identity for evolution trace.\n"
            << "      --semantic-node-exchange=DIR Native public SemanticNode TSV export directory.\n"
            << "      --semantic-node-exchange-mode=MODE trace (five files, default) or snapshot (two files).\n"
            << "      --semantic-node-exchange-stage=STAGE Snapshot: Init, SplitArray (default), InferAllWidth, RemoveDeadNodes0, ExprOpt, UsedBits, SplitNodes, AfterSplitNodes, RemoveDeadNodes1; F32 writes P0-P4 and stops at RemoveDeadNodes1.\n"
            << "      --semantic-node-exchange-pass=PASS Trace: splitArray (default), dce, or pipeline.\n"
            << "      --timing-output=PATH        Write monotonic pass/boundary wall-time JSONL.\n"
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
    OPT_TRACE_INPUT_SHA256,
    OPT_DUMP_EXPRESSIONS,
    OPT_DUMP_EXPRESSION_IDS,
    OPT_DUMP_EXPRESSION_CLOSURE,
    OPT_DUMP_EXPRESSION_MAX_NODES,
    OPT_SEMANTIC_NODE_EXCHANGE,
    OPT_SEMANTIC_NODE_EXCHANGE_MODE,
    OPT_SEMANTIC_NODE_EXCHANGE_STAGE,
    OPT_SEMANTIC_NODE_EXCHANGE_PASS,
    OPT_TIMING_OUTPUT,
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
      {"trace-input-sha256", required_argument, nullptr, 0},
      {"dump-expressions", required_argument, nullptr, 0},
      {"dump-expression-ids", required_argument, nullptr, 0},
      {"dump-expression-closure", required_argument, nullptr, 0},
      {"dump-expression-max-nodes", required_argument, nullptr, 0},
      {"semantic-node-exchange", required_argument, nullptr, 0},
      {"semantic-node-exchange-mode", required_argument, nullptr, 0},
      {"semantic-node-exchange-stage", required_argument, nullptr, 0},
      {"semantic-node-exchange-pass", required_argument, nullptr, 0},
      {"timing-output", required_argument, nullptr, 0},
      {nullptr, no_argument, nullptr, 0},
  };

  bool explicitJson = false;
  bool explicitDot = false;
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
                         globalConfig.SemanticNodeExchangeStage == "SplitArray" ||
                         globalConfig.SemanticNodeExchangeStage == "InferAllWidth" ||
                         globalConfig.SemanticNodeExchangeStage == "RemoveDeadNodes0" ||
                         globalConfig.SemanticNodeExchangeStage == "ExprOpt" ||
                         globalConfig.SemanticNodeExchangeStage == "UsedBits" ||
                         globalConfig.SemanticNodeExchangeStage == "SplitNodes" ||
                         globalConfig.SemanticNodeExchangeStage == "AfterSplitNodes" ||
                         globalConfig.SemanticNodeExchangeStage == "RemoveDeadNodes1" ||
                         globalConfig.SemanticNodeExchangeStage == "F32", "Invalid SemanticNode exchange stage %s", optarg);
                  break;
                case OPT_SEMANTIC_NODE_EXCHANGE_PASS:
                  globalConfig.SemanticNodeExchangePass = optarg;
                  Assert(globalConfig.SemanticNodeExchangePass == "splitArray" ||
                         globalConfig.SemanticNodeExchangePass == "dce" ||
                         globalConfig.SemanticNodeExchangePass == "pipeline", "Invalid SemanticNode exchange pass %s", optarg);
                  break;
                case OPT_TIMING_OUTPUT:
                  Assert(optarg[0] != '\0', "Stage timing output path must not be empty");
                  globalConfig.TimingOutput = optarg;
                  break;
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
  if (globalConfig.SemanticNodeExchangeStage == "F32") {
    Assert(globalConfig.SemanticNodeExchangeMode == "snapshot" &&
           !globalConfig.SemanticNodeExchangePath.empty(),
           "F32 capture requires snapshot mode and an exchange directory");
    Assert(globalConfig.StopAfterStage.empty() || globalConfig.StopAfterStage == "RemoveDeadNodes1",
           "F32 capture must stop at RemoveDeadNodes1");
    globalConfig.StopAfterStage = "RemoveDeadNodes1";
  }

  size_t size = 0, mapSize = 0;
  char *strbuf;
  FUNC_TIMER(strbuf = readFile(InputFileName, size, mapSize));

  PNode* globalRoot;
  FUNC_TIMER(globalRoot= parseFIR(strbuf));
  munmap(strbuf, mapSize);

  FUNC_WRAPPER(g = AST2Graph(globalRoot), "Init");

  FUNC_TIMER(g->splitArray());
  if (handleStageBoundary(g, "SplitArray", dumpIdx)) return 0;

  FUNC_TIMER(g->detectLoop());
  if (handleStageBoundary(g, "DetectLoop", dumpIdx)) return 0;

  FUNC_WRAPPER(g->topoSort(), "TopoSort");

  FUNC_TIMER(g->inferAllWidth());
  if (handleStageBoundary(g, "InferAllWidth", dumpIdx)) return 0;

  FUNC_WRAPPER(g->removeDeadNodes(), "RemoveDeadNodes");

  FUNC_WRAPPER(g->exprOpt(), "ExprOpt");

  FUNC_TIMER(g->usedBits());
  if (handleStageBoundary(g, "UsedBits", dumpIdx)) return 0;

  FUNC_TIMER(g->splitNodes());
  if (handleStageBoundary(g, "SplitNodes", dumpIdx)) return 0;

  if (handleStageBoundary(g, "AfterSplitNodes", dumpIdx)) return 0;

  FUNC_WRAPPER(g->removeDeadNodes(), "RemoveDeadNodes1");

  FUNC_WRAPPER(g->constantAnalysis(), "ConstantAnalysis");

  FUNC_WRAPPER(g->removeDeadNodes(), "RemoveDeadNodes");

  FUNC_WRAPPER(g->aliasAnalysis(), "AliasAnalysis");

  FUNC_WRAPPER(g->patternDetect(), "PatternDetect");

  FUNC_WRAPPER(g->commonExpr(), "CommonExpr");

  FUNC_WRAPPER(g->removeDeadNodes(), "RemoveDeadNodes");

  FUNC_WRAPPER(g->graphPartition(), "graphPartition");

  FUNC_WRAPPER(g->replicationOpt(), "Replication");

  // FUNC_WRAPPER(g->mergeRegister(), "MergeRegister");

  // FUNC_WRAPPER(g->constructRegs(), "ConstructRegs");
  FUNC_TIMER(g->generateStmtTree());
  if (handleStageBoundary(g, "GenerateStmtTree", dumpIdx)) return 0;

  FUNC_TIMER(g->instsGenerator());
  if (handleStageBoundary(g, "InstsGenerator", dumpIdx)) return 0;

  FUNC_WRAPPER(g->cppEmitter(), "Final");

  TIMER_END(total);

  return 0;
}
