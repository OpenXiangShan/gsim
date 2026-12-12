CC ?= clang
CFLAGS ?= -O2 -Wall -Wextra -Werror
TARGET ?= libhugify_text.so

.PHONY: all clean

all: $(TARGET)

$(TARGET): libhugify_text.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -shared -fPIC $< -o $@

clean:
	rm -f $(TARGET)
