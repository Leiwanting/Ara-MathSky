#!/usr/bin/env bash
# Ara-MathSky 一键编译 / 启动
#   ./build.sh              编译（默认 CC=cc）
#   ./build.sh gcc          指定编译器（gcc / clang / cc）
#   ./build.sh --run        编译并直接进 REPL
#   ./build.sh --test       编译并跑回归测试
set -euo pipefail

CC_BIN="${CC:-cc}"
MODE=""
case "${1:-}" in
    gcc|clang|cc) CC_BIN="$1" ;;
    --run)        MODE=run ;;
    --test)       MODE=test ;;
    "")           ;;
    *) echo "用法: ./build.sh [gcc|clang|cc|--run|--test]" >&2; exit 2 ;;
esac
# 允许 ./build.sh --test gcc 这种组合
case "${2:-}" in
    gcc|clang|cc) CC_BIN="$2" ;;
    "")           ;;
    *) echo "未知编译器: $2" >&2; exit 2 ;;
esac

echo "编译器: $CC_BIN"
make CC="$CC_BIN"

case "$MODE" in
    run)  exec ./ara ;;
    test) make test CC="$CC_BIN" ;;
    *)
        echo
        echo "构建完成：./ara"
        echo "  启动 REPL      : ./ara"
        echo "  单条表达式     : ./ara \"1/2 + 1/3\""
        echo "  回归测试       : make test"
        echo "  Sanitizer 版   : make debug && make test-asan"
        ;;
esac
