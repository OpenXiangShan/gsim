#include "common.h"
#include "syntax.hh"
#include "Parser.h"
#include <future>
#include <mutex>

#define MODULES_PER_TASK 5

typedef struct TaskRecord {
  off_t offset;
  size_t len;
  int lineno;
  int id;
} TaskRecord;

struct ParseContext {
  char* strbuf = nullptr;
  std::vector<TaskRecord> taskQueue;
  std::mutex m;
  std::vector<PList*> lists;
  PNode* globalRoot = nullptr;
};

static const char* moduleHeaderKeywords[] = {
  "module ",
  "public module ",
  "private module ",
  "protected module ",
  "extmodule ",
  "public extmodule ",
  "private extmodule ",
  "protected extmodule ",
  "intmodule ",
  "public intmodule ",
  "private intmodule ",
  "protected intmodule "
};

static inline bool startsWithKeyword(const char* str, const char* keyword) {
  size_t len = strlen(keyword);
  return strncmp(str, keyword, len) == 0;
}

static char* findNextModuleMarker(char* start) {
  if (!start) return nullptr;
  char* cursor = start;
  while (true) {
    char* newline = strchr(cursor, '\n');
    if (!newline) return nullptr;
    char* after = newline + 1;
    if (after[0] == '\0') return nullptr;
    if (after[0] == ' ' && after[1] == ' ') {
      char* tokenStart = after + 2;
      for (const char* keyword : moduleHeaderKeywords) {
        if (startsWithKeyword(tokenStart, keyword)) {
          return newline;
        }
      }
    }
    cursor = newline + 1;
  }
}

static void parseFunc(ParseContext* ctx, ParseArena* arena) {
  while (true) {
    TaskRecord e;
    {
      std::lock_guard<std::mutex> lk(ctx->m);
      e = ctx->taskQueue.back();
      ctx->taskQueue.pop_back();
    }

    if (e.id == -1) { return; }
    //Log("e.offset = %ld, e.lineno = %d", e.offset, e.lineno);
    //for (int i = 0; i < 100; i ++) { putchar(ctx->strbuf[e.offset + i]); } putchar('\n');

    std::istringstream streamBuf(ctx->strbuf + e.offset);
    Parser::Lexical lexical(streamBuf, std::cout, arena);
    Parser::Syntax syntax(&lexical);
    lexical.set_lineno(e.lineno);
    syntax.parse();

    ctx->lists[e.id] = lexical.list;
    if (e.id == 0) {
      assert(lexical.root != NULL);
      ctx->globalRoot = lexical.root;
    }
  }
}

ParsedAST parseFIR(char *strbuf) {
  ParseContext ctx;
  ctx.strbuf = strbuf;
  const int nrThread = globalConfig.NumThreads;
  std::vector<std::future<void>> threads(nrThread);
  std::vector<ParseArena> arenas(nrThread);

  // create tasks
  char *prev = strbuf;
  int next_lineno = 1;
  int id = 0;
  int modules = 0;

  std::vector<char*> moduleMarkers;
  char* marker = findNextModuleMarker(prev);
  while (marker) {
    moduleMarkers.push_back(marker);
    marker = findNextModuleMarker(marker + 1);
  }
  modules = moduleMarkers.size();

  if (moduleMarkers.empty()) {
    ctx.taskQueue.push_back(TaskRecord{prev - strbuf, strlen(prev) + 1, next_lineno, id});
    id ++;
  } else {
    size_t idx = 0;
    while (idx < moduleMarkers.size()) {
      int prev_lineno = next_lineno;
      size_t nextIdx = idx + MODULES_PER_TASK;
      bool isEnd = nextIdx >= moduleMarkers.size();
      char* split = nullptr;
      if (!isEnd) {
        split = moduleMarkers[nextIdx];
        assert(split[0] == '\n');
        split[0] = '\0';
        for (char *q = prev; (q = strchr(q, '\n')) != NULL; next_lineno ++, q ++);
        next_lineno ++; // '\0' is overwritten originally from '\n', so count it
      }
      ctx.taskQueue.push_back(TaskRecord{prev - strbuf, strlen(prev) + 1, prev_lineno, id});
      id ++;
      if (isEnd) break;
      prev = split + 1;
      idx = nextIdx;
    }
  }
  printf("[Parser] using %d threads to parse %d modules with %d tasks\n",
      nrThread, modules, id);
  ctx.lists.assign(id, nullptr);
  for (int i = 0; i < nrThread; i ++) {
    ctx.taskQueue.push_back(TaskRecord{0, 0, -1, -1}); // exit flags
  }

  // sort to handle the largest module first
  std::sort(ctx.taskQueue.begin(), ctx.taskQueue.end(),
      [](TaskRecord &a, TaskRecord &b){ return a.len < b.len; });

  // create threads
  for (int i = 0; i < nrThread; i ++) {
    threads[i] = std::async(std::launch::async, parseFunc, &ctx, &arenas[i]);
  }

  for (int i = 0; i < nrThread; i ++) {
    printf("[Parser] waiting for thread %d/%d...\n", i, nrThread - 1);
    threads[i].get();
  }
  assert(ctx.taskQueue.empty());

  printf("[Parser] merging lists...\n");
  TIMER_START(MergeList);
  for (int i = 1; i < id; i ++) {
    ctx.lists[0]->concat(ctx.lists[i]);
  }
  ctx.globalRoot->child.assign(ctx.lists[0]->siblings.begin(), ctx.lists[0]->siblings.end());
  TIMER_END(MergeList);

  return ParsedAST{ctx.globalRoot, std::move(arenas)};
}
