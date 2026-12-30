##############################################
### Optimized Linux CLI (make RELEASE=1 build-gsim or wheel)
##############################################

RELEASE_DIR := $(BUILD_DIR)/release
GSIM_BUILD_DIR := $(RELEASE_DIR)/gsim
DEPS := $(abspath $(RELEASE_DIR)/deps)
GSIM_VERSION := $(or $(GSIM_VERSION),0.0.0.dev0+g$(shell git rev-parse --short HEAD 2>/dev/null || echo unknown))
override MALLOC := jemalloc

ifeq ($(shell uname -m),x86_64)
  RELEASE_ARCH := x86-64-v3
  GMP_CONFIG := --enable-fat
else ifeq ($(shell uname -m),aarch64)
  RELEASE_ARCH := armv8-a
  GMP_CONFIG := --build=aarch64-linux-gnu
  JEMALLOC_CONFIG := --with-lg-page=16
else
  $(error Unsupported GSIM release architecture)
endif

RELEASE_CC := $(shell $(CXX) -print-prog-name=clang)
RELEASE_FLAGS := -march=$(RELEASE_ARCH) -fno-pie -fno-plt -ffunction-sections -fdata-sections
RELEASE_LDFLAGS := -fuse-ld=lld -no-pie -Wl,--gc-sections
CXXFLAGS += $(RELEASE_FLAGS) -flto -I$(DEPS)/include
GSIM_LDFLAGS := $(RELEASE_LDFLAGS) -Wl,-s
GSIM_ARCHIVES := $(DEPS)/lib/libgmp.a $(DEPS)/lib/libjemalloc.a
GSIM_DEPS := mk/release.mk $(DEPS)/include/gmp.h $(DEPS)/include/jemalloc/jemalloc.h

GMP_SRC := $(RELEASE_DIR)/gmp
GMP_URL ?= https://ftp.gnu.org/gnu/gmp/gmp-6.3.0.tar.xz
GMP_SHA256 := a3c2b80201b89e68616f4ad30bc66aee4927c3ce50e33929ca819d5c43538898
JEMALLOC_SRC := $(RELEASE_DIR)/jemalloc
JEMALLOC_URL ?= https://github.com/jemalloc/jemalloc/releases/download/5.4.0/jemalloc-5.4.0.tar.bz2
JEMALLOC_SHA256 := 200776fac271093e7c2f21edd6d62657ecd2be578d9328633f2a86bfa6ef4f1d

define fetch-release-source
	rm -rf $(1)
	mkdir -p $(1) $(DEPS)/licenses
	curl -fsSL --retry 4 --retry-all-errors $(2) -o $(1)/archive
	echo '$(3)  $(1)/archive' | sha256sum -c -
	tar -C $(1) -xf $(1)/archive --strip-components=1
endef

# Group each header with its archive. Guard recursive makes because make -n
# still executes them even when it skipped the preceding configure step.
RELEASE_CONFIGURE := ./configure --prefix=$(DEPS) --enable-static --disable-shared \
                     CC=$(RELEASE_CC) CXX=$(CXX) LDFLAGS='$(RELEASE_LDFLAGS)'

$(DEPS)/lib/libgmp.a $(DEPS)/include/gmp.h &: mk/release.mk
	$(call fetch-release-source,$(GMP_SRC),$(GMP_URL),$(GMP_SHA256))
	cd $(GMP_SRC) && $(RELEASE_CONFIGURE) CFLAGS=-O3 $(GMP_CONFIG)
	if test -f $(GMP_SRC)/Makefile; then $(MAKE) -C $(GMP_SRC) install; fi
	cp $(GMP_SRC)/COPYING.LESSERv3 $(GMP_SRC)/COPYINGv3 $(DEPS)/licenses/

$(DEPS)/lib/libjemalloc.a $(DEPS)/include/jemalloc/jemalloc.h &: mk/release.mk
	$(call fetch-release-source,$(JEMALLOC_SRC),$(JEMALLOC_URL),$(JEMALLOC_SHA256))
	cd $(JEMALLOC_SRC) && $(RELEASE_CONFIGURE) $(JEMALLOC_CONFIG) \
	  CFLAGS='-O3 $(RELEASE_FLAGS)' CXXFLAGS='-O3 $(RELEASE_FLAGS)'
	if test -f $(JEMALLOC_SRC)/Makefile; then $(MAKE) -C $(JEMALLOC_SRC) install_include install_lib_static; fi
	cp $(JEMALLOC_SRC)/COPYING $(DEPS)/licenses/jemalloc-COPYING

.PHONY: wheel
wheel: $(GSIM_BIN)
	cd $(RELEASE_DIR) && bash $(abspath scripts/release/wheel.sh) $(abspath $<) '$(GSIM_VERSION)' $(DEPS)/licenses
