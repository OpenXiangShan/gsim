/* libhugify_text.c - Map the main executable's .text segment onto 2MB THP.

   When loaded into a process, the constructor locates the main binary's r-xp
   VMA and backs its 2MB-aligned range with 2MB transparent huge pages:
     - Linux >= 7.2: tries in-place file-backed collapse (MADV_COLLAPSE)
       first to preserve page-cache sharing across independent processes.
     - Otherwise (or on collapse failure): falls back to remapping the range
       onto anonymous 2MB THP (same path as LLVM BOLT's hugifyWithAnonPages).

   Build:
     cc -O2 -shared -fPIC libhugify_text.c -o libhugify_text.so

   Usage (option 1 - LD_PRELOAD, no binary changes):
     LD_PRELOAD=./libhugify_text.so ./your_program [args...]

   Usage (option 2 - dynamic linking, no LD_PRELOAD needed):
     cc ... -Wl,--no-as-needed -L/path/to/dir -lhugify_text \
            -Wl,-rpath,/path/to/dir

     IMPORTANT: libhugify_text MUST be loaded as a separate shared library.
     Never compile it into the main executable or link it statically (.a):
     the anonymous-THP path overwrites the main .text via mmap(MAP_FIXED)
     and would unmap its own executing instructions, causing SIGSEGV.

   Environment variables (set to non-empty, non-"0" value to enable):
     HUGIFY_DISABLE     Skip hugification entirely (useful when dynamically
                        linked with option 2).
     HUGIFY_VERBOSE     Print selected mode, address range, and coverage.
     HUGIFY_DUMP_SMAPS  Implies HUGIFY_VERBOSE; dump /proc/self/smaps for
                        the .text range after remapping to verify huge pages.

   Linking suggestion:
     By default, PIE executables load .text on a 4KB boundary, leaving up to
     2MB unaligned at both the start and end of .text outside huge pages.
     Link the target binary with 2MB segment alignment for 100% coverage:

       -Wl,-z,max-page-size=2097152 -Wl,-z,common-page-size=2097152

     (Requires /sys/kernel/mm/transparent_hugepage/enabled != [never].)  */

#define _GNU_SOURCE
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/utsname.h>
#include <unistd.h>

#ifndef PR_SET_THP_DISABLE
#define PR_SET_THP_DISABLE 41
#endif

#ifndef MADV_COLLAPSE
#define MADV_COLLAPSE 25
#endif

static const size_t HUGE_PAGE_BYTES = 2UL * 1024 * 1024;

static int env_enabled(const char *name) {
  const char *val = getenv(name);
  return val != NULL && val[0] != '\0' && strcmp(val, "0") != 0;
}

static int isKernelVersionAtLeast(unsigned req_major, unsigned req_minor) {
  struct utsname u;
  if (uname(&u) != 0) {
    return 0;
  }
  unsigned major = 0, minor = 0;
  if (sscanf(u.release, "%u.%u", &major, &minor) != 2) {
    return 0;
  }
  return (major > req_major) || (major == req_major && minor >= req_minor);
}

// In-place collapse of file-backed .text into 2MB pagecache THP (Linux >= 7.2).
// Requires [From, To) to be 2MB-aligned, non-empty, and inside the r-xp VMA.
// Returns 0 on success, -1 on failure (caller falls back to anon pages).
static int hugifyInPlaceCollapse(uint8_t *From, uint8_t *To, int verbose) {
  const size_t Size = (size_t)(To - From);

  if (madvise(From, Size, MADV_HUGEPAGE) < 0) {
    if (verbose) {
      fprintf(stderr,
              "[hugify] in-place MADV_HUGEPAGE failed (%s), falling back to anon-pages\n",
              strerror(errno));
    }
    return -1;
  }

  if (madvise(From, Size, MADV_COLLAPSE) < 0) {
    if (verbose) {
      fprintf(stderr,
              "[hugify] in-place MADV_COLLAPSE failed (%s), falling back to anon-pages\n",
              strerror(errno));
    }
    return -1;
  }

  return 0;
}

// Mirrors hugifyWithAnonPages() in llvm-project/bolt/runtime/hugify.cpp.
// CopySize <= (To - From): allows rounding To up to a 2MB boundary when the
// trailing gap up to To is unmapped (e.g. with -z max-page-size=2097152).
static int hugifyWithAnonPages(uint8_t *From, uint8_t *To, size_t CopySize) {
  const size_t Size = (size_t)(To - From);

  uint8_t *Mem = (uint8_t *)mmap(NULL, Size, PROT_READ | PROT_WRITE,
                                 MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (Mem == MAP_FAILED) {
    fprintf(stderr, "[hugify] could not allocate temp buffer for text move: %s\n",
            strerror(errno));
    return -1;
  }

  // Copy the code to a temporary location.
  memcpy(Mem, From, CopySize);

  // Map out the existing file-backed code with anonymous pages.
  if (mmap(From, Size, PROT_READ | PROT_WRITE,
           MAP_FIXED | MAP_ANONYMOUS | MAP_PRIVATE, -1, 0) == MAP_FAILED) {
    fprintf(stderr,
            "[hugify] failed to mmap memory for large page move: %s\n",
            strerror(errno));
    _exit(1);
  }

  // Mark the code pages to be huge pages.
  if (madvise(From, Size, MADV_HUGEPAGE) < 0) {
    fprintf(stderr, "[hugify] warning: MADV_HUGEPAGE failed: %s\n",
            strerror(errno));
  }

  // Copy the code back (faults in 2MB anonymous huge pages).
  // Touch full Size (zero-padded tail) so the last 2MB hugepage is faulted in too.
  memcpy(From, Mem, Size);

  // Change permission back to read + exec.
  if (mprotect(From, Size, PROT_READ | PROT_EXEC) < 0) {
    fprintf(stderr, "[hugify] mprotect PROT_READ|PROT_EXEC failed: %s\n",
            strerror(errno));
    _exit(1);
  }

  munmap(Mem, Size);
  return 0;
}

static void dump_smaps_range(uintptr_t range_start, uintptr_t range_end) {
  FILE *fp = fopen("/proc/self/smaps", "r");
  if (!fp) {
    perror("[hugify] fopen /proc/self/smaps");
    return;
  }
  char line[512];
  int printing = 0;
  fprintf(stderr, "[hugify] === /proc/self/smaps for text range [0x%lx, 0x%lx) ===\n",
          (unsigned long)range_start, (unsigned long)range_end);
  while (fgets(line, sizeof(line), fp)) {
    uintptr_t s = 0, e = 0;
    char perms[8];
    if (line[0] != ' ' && sscanf(line, "%lx-%lx %7s", &s, &e, perms) == 3) {
      printing = (e > range_start && s < range_end);
    }
    if (printing) {
      fputs(line, stderr);
    }
  }
  fprintf(stderr, "[hugify] === end smaps ===\n");
  fclose(fp);
}

__attribute__((constructor))
static void hugify_main_text(void) {
  if (env_enabled("HUGIFY_DISABLE")) {
    return;
  }

  char exe_path[4096];
  ssize_t len = readlink("/proc/self/exe", exe_path, sizeof(exe_path) - 1);
  if (len <= 0) {
    return;
  }
  exe_path[len] = '\0';

  FILE *fp = fopen("/proc/self/maps", "r");
  if (!fp) {
    return;
  }

  uintptr_t vma_start = 0, vma_end = 0;
  // Avoid overlapping with next segment when rounding end up to HUGE_PAGE_BYTES.
  uintptr_t next_vma_start = (uintptr_t)-1;
  int found = 0;
  char line[4096];
  char path[4096];
  while (fgets(line, sizeof(line), fp)) {
    uintptr_t s = 0, e = 0;
    char perms[8];
    // <start>-<end> <perms> <offset> <dev> <inode> <pathname>
    int n = sscanf(line, "%lx-%lx %7s %*s %*s %*s %4095[^\n]",
                   &s, &e, perms, path);
    if (found) {
      next_vma_start = s;
      break;
    }
    if (n >= 4 && strcmp(perms, "r-xp") == 0 && strcmp(path, exe_path) == 0) {
      vma_start = s;
      vma_end = e;
      found = 1;
    }
  }
  fclose(fp);

  if (!found || vma_end - vma_start < HUGE_PAGE_BYTES) {
    return;
  }

  uintptr_t from = (vma_start + HUGE_PAGE_BYTES - 1) & ~(HUGE_PAGE_BYTES - 1);
  // to_up may exceed vma_end when rounding up to a 2MB boundary.
  uintptr_t to_up = (vma_end + HUGE_PAGE_BYTES - 1) & ~(HUGE_PAGE_BYTES - 1);
  // In-place collapse must stay within the existing file-backed VMA.
  uintptr_t to_down = vma_end & ~(HUGE_PAGE_BYTES - 1);
  // Try to_up first for anon pages, unless it overlaps with next segment.
  uintptr_t to = (to_up <= next_vma_start) ? to_up : to_down;
  if (to <= from) {
    return;
  }

  int dump_smaps = env_enabled("HUGIFY_DUMP_SMAPS");
  int verbose = env_enabled("HUGIFY_VERBOSE") || dump_smaps;

  prctl(PR_SET_THP_DISABLE, 0, 0, 0, 0);

  const char *mode = "anon-pages";
  uintptr_t effective_to = to;

  if (isKernelVersionAtLeast(7, 2) && to_down > from &&
      hugifyInPlaceCollapse((uint8_t *)from, (uint8_t *)to_down, verbose) == 0) {
    mode = "in-place-collapse";
    effective_to = to_down;
  } else {
    // copy_size = min(vma_end, to) - from
    size_t copy_size =
        (vma_end < to) ? (size_t)(vma_end - from) : (size_t)(to - from);
    if (hugifyWithAnonPages((uint8_t *)from, (uint8_t *)to, copy_size) != 0) {
      return;
    }
  }

  if (verbose) {
    size_t vma_sz = vma_end - vma_start;
    size_t covered =
        (vma_end < effective_to ? vma_end : effective_to) - from;
    fprintf(stderr,
            "[hugify] mode=%s exe=%s r-xp=[0x%lx, 0x%lx) (%.2f MB) -> hugified=[0x%lx, 0x%lx) (%.2f MB, covers %.2f%% of .text)\n",
            mode, exe_path, (unsigned long)vma_start, (unsigned long)vma_end,
            vma_sz / (1024.0 * 1024.0), (unsigned long)from,
            (unsigned long)effective_to,
            (effective_to - from) / (1024.0 * 1024.0),
            100.0 * covered / vma_sz);
  }

  if (dump_smaps) {
    dump_smaps_range(vma_start,
                     effective_to > vma_end ? effective_to : vma_end);
  }
}
