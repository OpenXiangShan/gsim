##############################################
### Allocator Detection
##############################################
# gsim allocates very heavily and frees almost nothing, which is the case the
# general purpose allocator handles worst. Linking a thread caching allocator
# is the single largest speedup available and does not change the output.
# Override with MALLOC=system to opt out, or MALLOC=<name> to force one.
# The probe links the same way the real binary will, LDFLAGS included, so a
# static build only picks an allocator that has a static archive.

MALLOC ?= auto
ifeq ($(MALLOC),auto)
  GSIM_MALLOC_NAME := $(shell for l in jemalloc mimalloc tcmalloc_minimal; do \
    if echo 'int main(){return 0;}' | $(CXX) $(LDFLAGS) -x c++ - -l$$l -o /dev/null 2>/dev/null; then echo $$l; break; fi; done)
else ifneq ($(MALLOC),system)
  GSIM_MALLOC_NAME := $(MALLOC)
endif

GSIM_MALLOC :=
GSIM_MALLOC_CFLAGS :=
ifneq ($(GSIM_MALLOC_NAME),)
  GSIM_MALLOC := -l$(GSIM_MALLOC_NAME)
  ifeq ($(GSIM_MALLOC_NAME),jemalloc)
    GSIM_MALLOC_CFLAGS := -DGSIM_MALLOC_JEMALLOC
  else ifeq ($(GSIM_MALLOC_NAME),mimalloc)
    GSIM_MALLOC_CFLAGS := -DGSIM_MALLOC_MIMALLOC
  else ifneq ($(filter tcmalloc tcmalloc_minimal,$(GSIM_MALLOC_NAME)),)
    GSIM_MALLOC_CFLAGS := -DGSIM_MALLOC_TCMALLOC
  endif
  $(info [gsim] linking allocator: $(GSIM_MALLOC))
else
  GSIM_MALLOC_CFLAGS := -DGSIM_MALLOC_SYSTEM
  $(info [gsim] no thread caching allocator found, using the system allocator)
endif

CXXFLAGS += $(GSIM_MALLOC_CFLAGS)
