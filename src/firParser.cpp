#include "common.h"
#include "syntax.hh"
#include "Parser.h"
#include <future>
#include <istream>
#include <mutex>
#include <streambuf>

#define MODULES_PER_TASK 5

typedef struct TaskRecord {
  off_t offset;
  size_t len;
  int lineno;
  int id;
} TaskRecord;

class MemBuf : public std::streambuf {
 public:
  MemBuf(const char* data, size_t len) {
    char* p = const_cast<char*>(data);
    setg(p, p, p + len);
  }
};

struct ParseContext {
  const char* strbuf = nullptr;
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

static inline bool startsWithKeyword(const char* str, const char* end, const char* keyword) {
  size_t len = strlen(keyword);
  return static_cast<size_t>(end - str) >= len && memcmp(str, keyword, len) == 0;
}

static const char* findNextModuleMarker(const char* start, const char* end) {
  if (!start || start >= end) return nullptr;
  const char* cursor = start;
  while (cursor < end) {
    const char* newline = static_cast<const char*>(memchr(cursor, '\n', static_cast<size_t>(end - cursor)));
    if (!newline) return nullptr;
    const char* after = newline + 1;
    if (after + 2 <= end && after[0] == ' ' && after[1] == ' ') {
      const char* tokenStart = after + 2;
      for (const char* keyword : moduleHeaderKeywords) {
        if (startsWithKeyword(tokenStart, end, keyword)) {
          return newline;
        }
      }
    }
    cursor = after;
  }
  return nullptr;
}

static size_t countNewlines(const char* begin, const char* end) {
  size_t count = 0;
  const char* p = begin;
  while (p < end) {
    const char* nl = static_cast<const char*>(memchr(p, '\n', static_cast<size_t>(end - p)));
    if (!nl) break;
    count++;
    p = nl + 1;
  }
  return count;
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

    MemBuf memBuf(ctx->strbuf + e.offset, e.len);
    std::istream streamBuf(&memBuf);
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

ParsedAST parseFIR(const char *strbuf, size_t size) {
  ParseContext ctx;
  ctx.strbuf = strbuf;
  const int nrThread = globalConfig.NumThreads;
  std::vector<std::future<void>> threads(nrThread);
  std::vector<ParseArena> arenas(nrThread);

  // create tasks
  const char* end = strbuf + size;
  const char* prev = strbuf;
  int next_lineno = 1;
  int id = 0;
  int modules = 0;

  std::vector<const char*> moduleMarkers;
  const char* marker = findNextModuleMarker(prev, end);
  while (marker) {
    moduleMarkers.push_back(marker);
    marker = findNextModuleMarker(marker + 1, end);
  }
  modules = moduleMarkers.size();

  if (moduleMarkers.empty()) {
    ctx.taskQueue.push_back(TaskRecord{0, size, next_lineno, id});
    id ++;
  } else {
    size_t idx = 0;
    while (idx < moduleMarkers.size()) {
      int prev_lineno = next_lineno;
      size_t nextIdx = idx + MODULES_PER_TASK;
      bool isEnd = nextIdx >= moduleMarkers.size();
      const char* chunkEnd = isEnd ? end : (moduleMarkers[nextIdx] + 1);
      if (!isEnd) {
        assert(*moduleMarkers[nextIdx] == '\n');
        next_lineno += static_cast<int>(countNewlines(prev, chunkEnd));
      }
      ctx.taskQueue.push_back(TaskRecord{prev - strbuf, static_cast<size_t>(chunkEnd - prev), prev_lineno, id});
      id ++;
      if (isEnd) break;
      prev = chunkEnd;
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
