/**
 * @file main.cpp
 * @brief start entry
 */

#include <stdio.h>

#include "common.h"
#include "graph.h"
#include "os.h"

#include <filesystem>
#include <sstream>
#include <system_error>
#include <thread>
#include <getopt.h>
#include <sched.h>
#include <cstdlib>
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

ParsedAST parseFIR(const char *strbuf, size_t size);
void preorder_traversal(PNode* root);
graph* AST2Graph(PNode* root);
void inferAllWidth();

/* The CPUs this process may actually run on. The affinity mask is what a
   shared or batch scheduled host grants, which can be far less than the
   machine holds; hardware_concurrency() covers the case where the mask cannot
   be read, and zero means the limit is unknown. */
static int availableThreads() {
  cpu_set_t affinity;
  if (sched_getaffinity(0, sizeof(affinity), &affinity) == 0) {
    int usable = CPU_COUNT(&affinity);
    if (usable > 0) return usable;
  }
  return (int)std::thread::hardware_concurrency();
}

/* Workers past that limit only contend for the same cores, so the requested
   count is held down to it whenever the limit is known. */
static int capThreads(int requested) {
  int limit = availableThreads();
  if (limit > 0 && requested > limit) return limit;
  return requested;
}

Config::Config() {
  EnableDumpGraph = false;
  DumpGraphDot = false;
  DumpGraphJson = false;
  DumpAssignTree = false;
  DumpConstStatus = false;
  TraceFst = false;
  FstMaxArrayElems = 1 << 20; // 1M elements cap for waveform handle emission
  FstMaxArrayWidth = 1 << 24;
  TraceFstNoNext = true;      // drop xxx$NEXT signals by default
  ParseOnly = false;
  NodeOptimizationLevel = 3;       // 1: named nodes, 2: module IO, 3: current behavior
  OutputDir = ".";
  SuperNodeMaxSize = 35;
  cppMaxSizeKB = -1;
  sep_module = "$";
  sep_aggr = "$$";
  MergeWhenSize = 5;
  When2muxBound = 2;
  LogLevel = 0;
  NumThreads = capThreads(10);
}
Config globalConfig;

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


#define FUNC_WRAPPER_INTERNAL(func, name, dumpCond) \
  do { \
    if (globalConfig.LogLevel > 0 && strlen(name) != 0) { \
      fprintf(stderr, "[GSIM] %s begin\n", name); \
      fflush(stderr); \
    } \
    struct timeval start = getTime(); \
    func; \
    struct timeval end = getTime(); \
    const char* label = strlen(name) ? name : "{" #func "}"; \
    showTime(label, start, end); \
    if (globalConfig.LogLevel > 0 && strlen(name) != 0) { \
      fprintf(stderr, "[GSIM] %s done\n", name); \
      fflush(stderr); \
    } \
    if (dumpCond && globalConfig.EnableDumpGraph && shouldDumpStage(name)) g->dump(std::to_string(dumpIdx ++) + name); \
  } while(0)

#define FUNC_TIMER(func)         FUNC_WRAPPER_INTERNAL(func, "", false)
#define FUNC_WRAPPER(func, name) FUNC_WRAPPER_INTERNAL(func, name, true)

static void printVersionBrief() {
  std::cout << "GSIM: " << GSIM_VERSION << "  "
            << "Allocator:" << os::getAllocator() << "\n";
}

static void printVersionDetail() {
  printVersionBrief();
  std::cout << "Build Date: " << GSIM_BUILD_DATE << "\n"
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
            << "      --threads=[num]              Number of worker threads used to parse the input\n"
            << "                                   (default: 10, held down to the available CPUs).\n"
            << "      --dump-json                  Dump graphs in JSON (disable dot unless --dump-dot is also set).\n"
            << "      --dump-dot                   Dump graphs in DOT (disable json unless --dump-json is also set).\n"
            << "      --dump-stages=a,b,c          Dump only the listed stages (e.g., Init,TopoSort,AliasAnalysis).\n"
            << "      --dump-assign-tree           Include assignTree structure in JSON dump (can be large).\n"
            << "      --dump-const-status          Dump per-node constant-analysis status before removing constants.\n"
            << "      --trace-fst                  Enable FST waveform support in generated C++ (defines FST_WAVE).\n"
	    << "      --trace-fst-max-elems=[num]  Max array elements to emit FST handles (0 for unlimited, default: 1048576).\n"
	    << "      --trace-fst-max-width=[num]  Max total array width in bits to emit FST handles (0 for unlimited, default: 16777216).\n"
            << "      --trace-fst-no-next=[0|1]    Filter next-state signals (xxx$NEXT); default 1 = filter out.\n"
            << "      --parse-only                 [Debug] Stop immediately after parseFIR and exit.\n"
            << "      --node-optimization-level=[1|2|3] Observe original signals; 1=non-_ declarations, 2=module IO, 3=runtime fields.\n"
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
    OPT_THREADS,
    OPT_DUMP_JSON,
    OPT_DUMP_DOT,
    OPT_DUMP_STAGES,
    OPT_DUMP_ASSIGN_TREE,
    OPT_DUMP_CONST_STATUS,
    OPT_TRACE_FST,
    OPT_TRACE_FST_MAX_ELEMS,
    OPT_TRACE_FST_MAX_WIDTH,
    OPT_TRACE_FST_NO_NEXT,
    OPT_PARSE_ONLY,
    OPT_NODE_OPTIMIZATION_LEVEL,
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
      {"threads", required_argument, nullptr, 0},
      {"dump-json", no_argument, nullptr, 0},
      {"dump-dot", no_argument, nullptr, 0},
      {"dump-stages", required_argument, nullptr, 0},
      {"dump-assign-tree", no_argument, nullptr, 0},
      {"dump-const-status", no_argument, nullptr, 0},
      {"trace-fst", no_argument, nullptr, 0},
      {"trace-fst-max-elems", required_argument, nullptr, 0},
      {"trace-fst-max-width", required_argument, nullptr, 0},
      {"trace-fst-no-next", required_argument, nullptr, 0},
      {"parse-only", no_argument, nullptr, 0},
      {"node-optimization-level", required_argument, nullptr, 0},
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
                case OPT_THREADS: {
                  int requested = 0;
                  /* Fewer than one worker leaves the parser tasks unclaimed. */
                  if (sscanf(optarg, "%d", &requested) != 1 || requested < 1) {
                    fprintf(stderr, "Error: --threads expects a positive number, got '%s'.\n", optarg);
                    printUsage(argv[0]);
                    std::cout.flush();
                    fflush(nullptr);
                    _exit(EXIT_FAILURE);
                  }
                  globalConfig.NumThreads = capThreads(requested);
                  if (globalConfig.NumThreads != requested) {
                    fprintf(stderr, "Warning: --threads=%d exceeds the %d CPUs available here, using %d.\n",
                        requested, globalConfig.NumThreads, globalConfig.NumThreads);
                  }
                  break;
                }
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
                case OPT_DUMP_ASSIGN_TREE:
                  globalConfig.DumpAssignTree = true;
                  break;
                case OPT_DUMP_CONST_STATUS:
                  globalConfig.DumpConstStatus = true;
                  break;
                case OPT_TRACE_FST:
                  globalConfig.TraceFst = true;
                  break;
                case OPT_TRACE_FST_MAX_ELEMS: {
                  unsigned long long val = strtoull(optarg, nullptr, 0);
                  globalConfig.FstMaxArrayElems = static_cast<size_t>(val);
                  break;
                }
                case OPT_TRACE_FST_MAX_WIDTH: {
                  unsigned long long val = strtoull(optarg, nullptr, 0);
                  globalConfig.FstMaxArrayWidth = static_cast<size_t>(val);
                  break;
                }
                case OPT_TRACE_FST_NO_NEXT: {
                  int v = atoi(optarg);
                  globalConfig.TraceFstNoNext = (v != 0);
                  break;
                }
                case OPT_PARSE_ONLY:
                  globalConfig.ParseOnly = true;
                  break;
                case OPT_NODE_OPTIMIZATION_LEVEL: {
                  int level = 0;
                  if (sscanf(optarg, "%d", &level) != 1 || level < 1 || level > 3) {
                    fprintf(stderr, "Error: --node-optimization-level expects 1, 2, or 3, got '%s'.\n", optarg);
                    printUsage(argv[0]);
                    std::cout.flush();
                    fflush(nullptr);
                    _exit(EXIT_FAILURE);
                  }
                  globalConfig.NodeOptimizationLevel = level;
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

static const char* readFile(const char *InputFileName, size_t &size) {
  int fd = open(InputFileName, O_RDONLY);
  assert(fd != -1);
  struct stat sb;
  int ret = fstat(fd, &sb);
  assert(ret != -1);
  size = static_cast<size_t>(sb.st_size);
  if (size == 0) {
    close(fd);
    return nullptr;
  }
  const char *buf = (const char *)mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
  assert(buf != MAP_FAILED);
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
  os::memoryAdvices();
  printVersionBrief();

  graph* g = NULL;
  static int dumpIdx = 0;
  const char *InputFileName = parseCommandLine(argc, argv);

  if (!globalConfig.ParseOnly) {
    std::error_code outputDirError;
    std::filesystem::create_directories(globalConfig.OutputDir, outputDirError);
    if (outputDirError) {
      fprintf(stderr, "Error: cannot create output directory '%s': %s\n",
              globalConfig.OutputDir.c_str(), outputDirError.message().c_str());
      return EXIT_FAILURE;
    }
  }

  size_t size = 0;
  const char *strbuf = nullptr;
  FUNC_TIMER(strbuf = readFile(InputFileName, size));

  ParsedAST ast;
  FUNC_TIMER(ast = parseFIR(strbuf, size));
  if (strbuf) munmap(const_cast<char *>(strbuf), size);

  if (globalConfig.ParseOnly) {
    ast.clear();
    TIMER_END(total);
    return 0;
  }

  FUNC_WRAPPER(g = AST2Graph(ast.root), "Init");
  ast.clear(); 
  // Currently GSIM doesn't use threads anymore after this point
  // So release memory for other threads manually here
  // Remove this if GSIM itself got multi-threaded in future
  os::releaseMemory();

  FUNC_TIMER(g->splitArray());

  FUNC_TIMER(g->detectLoop());

  FUNC_WRAPPER(g->topoSort(), "TopoSort");

  FUNC_TIMER(g->inferAllWidth());

  FUNC_WRAPPER(g->removeDeadNodes(), "RemoveDeadNodes");

  FUNC_WRAPPER(g->exprOpt(), "ExprOpt");

  FUNC_TIMER(g->usedBits());

  FUNC_TIMER(g->splitNodes());

  if (globalConfig.EnableDumpGraph && shouldDumpStage("AfterSplitNodes")) g->dump(std::to_string(dumpIdx ++) + "AfterSplitNodes");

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

  FUNC_TIMER(g->instsGenerator());

  FUNC_WRAPPER(g->cppEmitter(), "Final");

  TIMER_END(total);

  return 0;
}
