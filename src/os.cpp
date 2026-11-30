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

namespace os {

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

}  // namespace os
