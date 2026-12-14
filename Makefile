CC ?= cc
CFLAGS ?= -std=c11 -fno-strict-aliasing -O2 -Wall -Wextra -Werror
SAN_FLAGS ?= -std=c11 -fno-strict-aliasing -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer
LUMEN_CFLAGS ?= --cflag -Wall --cflag -Wextra --cflag -Werror
LDFLAGS ?= -lpthread -lm

SEED = bootstrap/lumen_stage1.c
RUNTIME_HDRS = $(wildcard runtime/*.h)
COMPILER_SRCS = $(wildcard compiler/src/*.lm std/*.lm std/*/*.lm std/*/*/*.lm)

.PHONY: all build bootstrap clean test test-san test-tsan examples bootstrap-verify bootstrap-update

all: build

# Compile ./lumen from the checked-in C11 seed (for bootstrapping only).
bootstrap: $(SEED) $(RUNTIME_HDRS)
	$(CC) $(CFLAGS) -Iruntime $(SEED) -o lumen $(LDFLAGS)

# Order-only helper: only bootstrap from C when ./lumen does not exist yet.
lumen:
	$(MAKE) bootstrap

# Self-hosted build: compile compiler/src/main.lm with Lumen itself.
build: $(COMPILER_SRCS) $(RUNTIME_HDRS) | lumen
	./lumen build compiler/src/main.lm --release $(LUMEN_CFLAGS) -o lumen.new
	mv lumen.new lumen

lumen-san: $(COMPILER_SRCS) $(RUNTIME_HDRS) | lumen
	./lumen build compiler/src/main.lm --release --emit-c /tmp/lumen_san_stage.c --emit-c-only
	$(CC) $(SAN_FLAGS) -Iruntime /tmp/lumen_san_stage.c -o lumen-san $(LDFLAGS)
	rm -f /tmp/lumen_san_stage.c

test: | lumen
	./tests/run_tests.sh ./lumen

examples: | lumen
	./examples/run_examples.sh ./lumen

test-san: lumen-san
	./tests/run_tests.sh ./lumen-san --san

test-tsan: | lumen
	./tests/run_tests.sh ./lumen --tsan

bootstrap-verify: $(COMPILER_SRCS) $(RUNTIME_HDRS) | lumen
	@set -e; \
	trap 'rm -f /tmp/lm_bs_s1 /tmp/lm_bs_s2 /tmp/lm_bs_s1.c /tmp/lm_bs_s2.c' EXIT; \
	./lumen build compiler/src/main.lm --release $(LUMEN_CFLAGS) --emit-c /tmp/lm_bs_s1.c -o /tmp/lm_bs_s1; \
	/tmp/lm_bs_s1 build compiler/src/main.lm --release $(LUMEN_CFLAGS) --emit-c /tmp/lm_bs_s2.c -o /tmp/lm_bs_s2; \
	cmp /tmp/lm_bs_s1.c /tmp/lm_bs_s2.c; \
	cmp /tmp/lm_bs_s2.c $(SEED); \
	./tests/run_tests.sh /tmp/lm_bs_s2; \
	echo "=== Fixed-point bootstrap verified ==="

bootstrap-update: $(COMPILER_SRCS) $(RUNTIME_HDRS) | lumen
	@set -e; \
	trap 'rm -f /tmp/lm_bs_s1 /tmp/lm_bs_s2 /tmp/lm_bs_s2.c /tmp/lm_bs_s3.c' EXIT; \
	./lumen build compiler/src/main.lm --release $(LUMEN_CFLAGS) -o /tmp/lm_bs_s1; \
	/tmp/lm_bs_s1 build compiler/src/main.lm --release $(LUMEN_CFLAGS) --emit-c /tmp/lm_bs_s2.c -o /tmp/lm_bs_s2; \
	/tmp/lm_bs_s2 build compiler/src/main.lm --release --emit-c /tmp/lm_bs_s3.c --emit-c-only; \
	cmp /tmp/lm_bs_s2.c /tmp/lm_bs_s3.c; \
	cp /tmp/lm_bs_s2.c $(SEED); \
	mv /tmp/lm_bs_s2 lumen; \
	echo "=== Updated $(SEED) at verified fixed point ==="

clean:
	rm -f lumen lumen.new lumen-san
