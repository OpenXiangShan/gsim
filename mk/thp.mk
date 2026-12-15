##############################################
### Transparent Huge Pages for EMU .text
##############################################
# Always align emu PT_LOAD segments to 2MB so .text starts on a 2MB boundary

THP ?= 0
EMU_LDFLAGS += -Xlinker -z -Xlinker max-page-size=2097152 -Xlinker -z -Xlinker common-page-size=2097152

HUGIFY_SRC := contrib/hugify-text/libhugify_text.c
HUGIFY_SO  := $(BUILD_DIR)/hugify/libhugify_text.so
THP_DEPS   :=

ifeq ($(THP),1)
  ifneq ($(filter bolt,$(MAKECMDGOALS)),)
    $(error THP=1 cannot be used with the 'bolt' target; BOLT manages its own hugify runtime)
  endif
  THP_DEPS := $(HUGIFY_SO)
  EMU_RUN_ENV += LD_PRELOAD=$(abspath $(HUGIFY_SO))$(if $(LD_PRELOAD),:$(LD_PRELOAD),)
  $(info [gsim] THP enabled for emu .text: $(HUGIFY_SO))
endif

$(HUGIFY_SO): $(HUGIFY_SRC)
	@mkdir -p $(@D) && echo + CC $<
	@$(CC) -O2 -Wall -Wextra -Werror -shared -fPIC $< -o $@
