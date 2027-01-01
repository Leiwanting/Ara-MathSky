# ---- 工具链与严格度 ----
# Debian/Ubuntu:  make CC=clang STRICT=1      (clang-19 警告最全)
# ZeroTermux:     make CC=clang               (不加 STRICT，避免新版 clang 噪音)
# 自带 gcc 对照:   make CC=gcc
CC ?= cc
# 链接器单独指定：部分 aarch64 环境 clang 前端一链接就段错误（编译正常），
# 此时 make LINKER=gcc-14 让链接走真 gcc，编译仍用 CC。默认跟随 CC。
LINKER ?= $(CC)
STRICT ?= 0
WARN_STRICT = -Wpedantic -Wshadow -Wstrict-prototypes -Wold-style-definition \
              -Wmissing-prototypes -Wcast-qual -Wwrite-strings
WARN = -Wall -Wextra $(if $(filter 1,$(STRICT)),$(WARN_STRICT))
CFLAGS ?= $(WARN) -O2 -Isrc -MMD -MP
LDFLAGS ?=
LDLIBS ?= -lm -lmpfr -lgmp

# Debian 13 (trixie) aarch64 实测已装: clang-19, gcc-14, libgmp-dev 6.3.0,
#   libmpfr-dev 4.2.2, libasan8/liblsan0。多版本共存时按名字挑：
#   make CC=clang-19   或   make CC=gcc-14

SRC = src/main.c src/lexer.c src/parser.c src/node.c src/number.c \
      src/simplify.c src/print.c src/env.c src/function.c src/diff.c \
      src/order.c src/rules.c src/integrate.c src/error.c src/cleanup.c \
      src/implicit.c src/param.c src/expand.c src/factor.c src/poly.c \
      src/partial.c src/det.c src/rref.c src/linear.c src/series.c \
      src/solve.c src/sum.c src/nonlinear.c src/limit.c src/trig.c
OBJ = $(SRC:.c=.o)
DEP = $(OBJ:.o=.d)
TARGET = ara

DEBUG_CFLAGS ?= -Wall -Wextra -g -O0 -fno-omit-frame-pointer \
                -fsanitize=address,undefined,leak \
                -fno-common -Isrc -MMD -MP
DEBUG_OBJ = $(SRC:.c=.debug.o)
DEBUG_DEP = $(DEBUG_OBJ:.debug.o=.debug.d)
DEBUG_TARGET = $(TARGET)_debug

PREFIX ?= /usr/local

$(TARGET): $(OBJ)
	$(LINKER) $(LDFLAGS) -o $@ $(OBJ) $(LDLIBS)
	@echo "构建 $(TARGET) 完成。运行：./$(TARGET)"

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

debug: $(DEBUG_TARGET)

$(DEBUG_TARGET): $(DEBUG_OBJ)
	$(LINKER) $(DEBUG_CFLAGS) $(LDFLAGS) -o $@ $(DEBUG_OBJ) $(LDLIBS)
	@echo "构建 $(DEBUG_TARGET) 完成。运行：./$(DEBUG_TARGET)"

%.debug.o: %.c
	$(CC) $(DEBUG_CFLAGS) -c $< -o $@

rebuild:
	$(MAKE) -B

install: $(TARGET)
	install -d $(DESTDIR)$(PREFIX)/bin
	install -m 755 $(TARGET) $(DESTDIR)$(PREFIX)/bin/$(TARGET)

uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/$(TARGET)

run: $(TARGET)
	./$<

# 原名 runbg，其实是同步运行 debug 版，改名以名副其实
run-debug: $(DEBUG_TARGET)
	./$<

# 回归测试：README 示例 golden test + 错误路径 + 边界输入
test: $(TARGET)
	@command -v bash >/dev/null 2>&1 && bash tests/run_tests.sh || sh tests/run_tests.sh ./$(TARGET)

# sanitizer 版回归（含错误路径泄漏检查）
# 某些环境里 ASan runtime 没排在库列表首位，对被测二进制单独预加载，
# 不污染脚本里的 sed/grep 等子进程。
ASAN_LIB ?= $(shell $(CC) -print-file-name=libasan.so 2>/dev/null)
# clang 或非 GCC 工具链可能返回不存在的名字，此时留空让 ASan 走常规加载
ASAN_PRELOAD := $(if $(wildcard $(ASAN_LIB)),$(ASAN_LIB),)
test-asan: $(DEBUG_TARGET)
	@ASAN_PRELOAD="$(ASAN_PRELOAD)" ASAN_OPTIONS=detect_leaks=1 \
		bash tests/run_tests.sh ./$(DEBUG_TARGET) asan

clean:
	rm -f $(TARGET) $(DEBUG_TARGET) $(OBJ) $(DEBUG_OBJ) $(DEP) $(DEBUG_DEP)

-include $(DEP)
-include $(DEBUG_DEP)

.PHONY: clean rebuild debug install uninstall run run-debug test test-asan
