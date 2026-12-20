#include "os.h"
#include "common.h"

#if defined(GSIM_MALLOC_JEMALLOC)
#include <jemalloc/jemalloc.h>
#elif defined(GSIM_MALLOC_MIMALLOC)
#include <mimalloc.h>
#elif defined(GSIM_MALLOC_TCMALLOC)
#include <gperftools/malloc_extension.h>
#elif defined(GSIM_MALLOC_SYSTEM) && defined(__GLIBC__)
#include <malloc.h>
#endif

#if defined(GSIM_MALLOC_JEMALLOC)
// Must be defined at global scope, jemalloc reads it before main()
// opt.thp / opt.metadata_thp are init-time only.
extern "C" __attribute__((used)) const char *malloc_conf =
    "thp:always,metadata_thp:always,dirty_decay_ms:300000,muzzy_decay_ms:300000";
#endif

namespace os {

void memoryAdvices() {
#if defined(GSIM_MALLOC_JEMALLOC)
  // Configured before main() via malloc_conf above.
#elif defined(GSIM_MALLOC_MIMALLOC)
  mi_option_set_enabled_default(mi_option_allow_large_os_pages, true);
  mi_option_set_default(mi_option_reset_delay, 300000); //5min
#elif defined(GSIM_MALLOC_TCMALLOC)
  // no much we can do
#elif defined(GSIM_MALLOC_SYSTEM) && defined(__GLIBC__)
  // no much we can do
#endif
}

void releaseMemory() {
#if defined(GSIM_MALLOC_JEMALLOC)
  // Purge unused dirty/muzzy pages across all arenas (e.g. idle worker-thread arenas).
  mallctl("arena." STR(MALLCTL_ARENAS_ALL) ".purge", nullptr, nullptr, nullptr, 0);
#elif defined(GSIM_MALLOC_MIMALLOC)
  mi_collect(true);
#elif defined(GSIM_MALLOC_TCMALLOC)
  MallocExtension::instance()->ReleaseFreeMemory();
#elif defined(GSIM_MALLOC_SYSTEM) && defined(__GLIBC__)
  malloc_trim(0);
#endif
}

std::string getAllocator() {
#if defined(GSIM_MALLOC_JEMALLOC)
  return "jemalloc"; 
#elif defined(GSIM_MALLOC_MIMALLOC)
  return "mimalloc";
#elif defined(GSIM_MALLOC_TCMALLOC)
  return "tcmalloc";
#elif defined(GSIM_MALLOC_SYSTEM) && defined(__GLIBC__)
  return "ptmalloc";
#endif
  return "unknown";
}

}  // namespace os
