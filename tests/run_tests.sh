#!/usr/bin/env bash
# Ara-MathSky 回归测试
#   bash tests/run_tests.sh ./ara
#   bash tests/run_tests.sh ./ara_debug asan
#
# 用例格式： 类型|表达式|期望
#   eq  归一化后精确相等；has 包含子串；err 必须是明确的错误信息（不是崩溃）
set -u

BIN="${1:-./ara}"
MODE="${2:-}"
ASAN_OPTIONS="${ASAN_OPTIONS:-detect_leaks=1}"
export ASAN_OPTIONS

if [ ! -x "$BIN" ]; then
    echo "找不到可执行文件：$BIN" >&2
    exit 2
fi

HAS_TIMEOUT=0
command -v timeout >/dev/null 2>&1 && HAS_TIMEOUT=1

pass=0
fail=0

# 某些环境里 ASan runtime 没排在库列表首位，需要显式预加载；
# 只作用于被测二进制，避免污染脚本里的 sed/grep 等子进程。
ASAN_PRELOAD="${ASAN_PRELOAD:-}"

run_bin() {
    if [ -n "$ASAN_PRELOAD" ]; then
        LD_PRELOAD="$ASAN_PRELOAD" "$BIN" "$@" 2>&1
    elif [ "$HAS_TIMEOUT" -eq 1 ]; then
        timeout 25 "$BIN" "$@" 2>&1
    else
        "$BIN" "$@" 2>&1
    fi
}

norm() {
    tr '\n' ' ' | sed 's/[[:space:]][[:space:]]*/ /g; s/^ //; s/ $//'
}

check_one() {
    local type="$1" expr="$2" expect="$3"
    local out rc
    out=$(run_bin "$expr")
    rc=$?
    [ "$HAS_TIMEOUT" -eq 1 ] && [ "$rc" -eq 124 ] && rc=124

    if [ "$rc" -ge 128 ] || [ "$rc" -eq 124 ]; then
        printf 'FAIL [%s] %s  —— 异常退出 rc=%d\n' "$type" "$expr" "$rc"
        printf '     %s\n' "$(printf '%s' "$out" | norm | cut -c1-160)"
        fail=$((fail + 1))
        return
    fi

    if [ "$MODE" = "asan" ]; then
        if printf '%s' "$out" | grep -qE 'AddressSanitizer|LeakSanitizer|runtime error:'; then
            printf 'FAIL [asan] %s  —— sanitizer 报错\n' "$expr"
            printf '     %s\n' "$(printf '%s' "$out" | grep -m1 -E 'ERROR: |runtime error:' )"
            fail=$((fail + 1))
            return
        fi
    fi

    local got
    got=$(printf '%s' "$out" | norm)
    case "$type" in
        eq)  [ "$got" = "$expect" ] && ok=1 || ok=0 ;;
        has) printf '%s' "$got" | grep -qF -- "$expect" && ok=1 || ok=0 ;;
        err) printf '%s' "$got" | grep -qF -- "$expect" && ok=1 || ok=0 ;;
        *)   ok=0 ;;
    esac

    if [ "$ok" -eq 1 ]; then
        pass=$((pass + 1))
    else
        printf 'FAIL [%s] %s\n' "$type" "$expr"
        printf '     期望: %s\n' "$expect"
        printf '     实际: %s\n' "$(printf '%s' "$got" | cut -c1-160)"
        fail=$((fail + 1))
    fi
}

# ---------------------------------------------------------------- 主用例
while IFS='|' read -r type expr expect; do
    [ -z "${type:-}" ] && continue
    case "$type" in \#*) continue ;; esac
    check_one "$type" "$expr" "$expect"
done <<'CASES'
eq|1 + 2|= 3
eq|1/2 + 1/3|= 5/6
eq|1.5 + 2.25|= 15/4
eq|sin(pi/6)|1/2
eq|sqrt(8)|2sqrt(2)
eq|i^2|-1
eq|diff(x^2, x)|2x
eq|integrate(x^2, x)|(1/3)x^3
eq|integrate(1/x, x)|log(x)
eq|factor(x^2 - 1)|(x - 1)*(x + 1)
eq|det([[x,1],[1,x]])|x^2 - 1
eq|[1,2]+[3,4]|[4, 6]
eq|cos(x)^2 - sin(x)^2|cos(2x)
eq|2sin(x)cos(x)|sin(2x)
eq|log(x) - log(y)|log(x/y)
eq|abs(9999999999999999999999)|9999999999999999999999
eq|sum(k, k, 1, 10)|55
eq|sum(k^2, k, 1, 10)|385
eq|sum(k^2+2k+1, k, 1, 10)|505
eq|sum(2^k, k, 0, 10)|2047
eq|sum(k^3,k,1,100)|25502500
eq|sum((k+1)^2,k,0,10)|506
eq|sum(3*2^k,k,1,5)|186
eq|sum(k,k,1,100000)|5000050000
eq|solve(x^2-5x+6=0, x)|x = 3 x = 2
eq|solve([x+y=5, x-y=1], [x,y])|x = 3 y = 2
eq|solve([x*y=6, x+y=5], [x,y])|解 1: x = 3 y = 2 解 2: x = 2 y = 3
eq|solve([x^2=4, y=x+1], [x,y])|解 1: x = 2 y = 3 解 2: x = -2 y = -1
has|eval(1/3, 50)|0.33333333333333333333333333333333333333333333333333
has|eval(pi, 30)|3.14159265358979323846264338328
has|series(exp(x), x, 0, 25)|(1/15511210043330985984000000)x^25
has|solve([x^2+y^2=25, x-y=1], [x,y])|x = 4
err|1/0|错误：除以 0
err|solve(sin(x)=0, x)|错误：不是线性方程
err|2^-9223372036854775808|错误：指数过大
err|identity(1000000000000)|错误：identity 的参数必须是 1..256 的整数
err|sum(k,k,1,100001)|错误：sum 的迭代次数过多
err|series(exp(x),x,0,100)|错误：series 的阶数必须是 0..64 的整数
err|@|非法字符
err|[[1,2],3]|矩阵的每一行必须是
err|transpose([1,2])|参数必须是矩阵
err|pi = 3|不能给内置常量
err|sin(x) = x|不能重定义内置函数
# ---------------- v2.3：符号极限 ----------------
eq|limit((x^2-1)/(x-1), x, 1)|2
eq|limit(sin(x)/x, x, 0)|1
eq|limit((1-cos(x))/x^2, x, 0)|1/2
eq|limit(1/x, x, inf)|0
eq|limit((2x^2+3)/(x^2-5), x, inf)|2
eq|limit(2x/(3x+1), x, inf)|2/3
eq|limit(x^3/(x^2+1), x, -inf)|-inf
eq|limit(1/x^2, x, 0)|inf
eq|limit(sqrt(x), x, 4)|2
eq|limit(log(x), x, 1)|0
has|limit(1/x, x, 0)|未能符号判定
# ---------------- v2.3：三角特殊角与诱导公式 ----------------
eq|sin(2pi/3)|(1/2)sqrt(3)
eq|cos(5pi/6)|-(1/2)sqrt(3)
eq|tan(2pi/3)|-sqrt(3)
eq|sin(pi/12)|(1/4)(-sqrt(2) + sqrt(6))
eq|tan(pi/12)|-sqrt(3) + 2
eq|sin(7pi/6)|-1/2
eq|sin(pi - x)|sin(x)
eq|cos(x + pi)|-cos(x)
eq|sin(pi/2 - x)|cos(x)
eq|sin(x + 2pi)|sin(x)
err|tan(pi/2)|无定义
# ---------------- v2.3：trigexpand / trigreduce ----------------
has|trigexpand(sin(2x))|sin(x)
eq|trigexpand(cos(2x))|cos(x)^2 - sin(x)^2
eq|trigexpand(sin(x+y))|sin(x)*cos(y) + cos(x)*sin(y)
has|trigexpand(sin(3x))|3sin(x)
eq|trigreduce(sin(x)^2 + cos(x)^2)|1
has|trigreduce(sin(x)^4)|cos(4x)
has|trigreduce(sin(a)+sin(b))|sin((1/2)a + (1/2)b)
eq|trigreduce(sin(x/2)^2)|-(1/2)cos(x) + 1/2
# ---------------- v2.3：多项式幂修复 ----------------
eq|gcd((x+1)^2, x+1, x)|x + 1
# 高次多项式：曾因漏清最高次 MPFR 系数而崩溃
has|solve((x+1)^4 = 0, x)|x = -1
eq|solve((x-1)^3 = 0, x)|x = 1 x = 1 x = 1

# ---------------- v2.4：部分分式重因子 / 假分式 ----------------
eq|integrate(1/(x-1)^2, x)|-1/(x - 1)
eq|integrate(1/(x-1)^3, x)|-1/2/(x - 1)^2
eq|integrate(x/(x-1)^2, x)|log(x - 1) - 1/(x - 1)
has|integrate(1/(x*(x-1)^2), x)|log(x/(x - 1))
has|integrate(1/(x^2*(x-1)), x)|1/x
eq|integrate(x^2/(x-1)^2, x)|log((x - 1)^2) + x - 1/(x - 1)
eq|integrate((x^2+1)/(x-1), x)|log((x - 1)^2) + (1/2)x^2 + x
has|integrate((x^3+1)/(x-1)^2, x)|(1/2)x^2
eq|partial_fraction(x, (x-1)^2, x)|1/(x - 1) + 1/(x - 1)^2
eq|partial_fraction(1, x*(x-1)^2, x)|-1/(x - 1) + 1/(x - 1)^2 + 1/x
eq|partial_fraction(x^2, (x-1)^2, x)|2/(x - 1) + 1/(x - 1)^2 + 1
eq|partial_fraction(1, (x-1)^2*(-x+1)^2, x)|1/(x - 1)^4
# ---------------- v2.4：三角替换 / 双曲替换 ----------------
eq|integrate(1/sqrt(1-x^2), x)|asin(x)
eq|integrate(1/sqrt(1+x^2), x)|log(sqrt(x^2 + 1) + x)
has|integrate(1/sqrt(x^2-1), x)|log(sqrt(x^2 - 1) + x)
has|integrate(sqrt(1-x^2), x)|asin(x)
has|integrate(sqrt(1+x^2), x)|log(sqrt(x^2 + 1) + x)
has|integrate(sqrt(x^2-1), x)|log(sqrt(x^2 - 1) + x)
eq|integrate(1/sqrt(4-x^2), x)|asin((1/2)x)
has|integrate(sqrt(4-x^2), x)|2asin((1/2)x)
eq|integrate(1/sqrt(x^2+2x+2), x)|log(sqrt(x^2 + 2x + 2) + x + 1)
# ---------------- v2.5：solve 数值回退的有理数还原 ----------------
eq|solve(3*x-1=0, x)|x = 1/3
eq|solve(2*x-1=0, x)|x = 1/2
eq|solve(4*x-1=0, x)|x = 1/4
eq|solve((x-1)^4=0, x)|x = 1 x = 1 x = 1 x = 1
eq|solve(x^3-3*x^2+3*x-1=0, x)|x = 1 x = 1 x = 1
has|solve(x^2-2=0, x)|sqrt(2)

# ---------------- v2.4：负一系数打印 / 复杂度保护 ----------------
eq|-1/x|-1/x
eq|-1/(x-1)|-1/(x - 1)
has|integrate(1/(x^100-1), x)|不支持的积分形式

CASES

# ---------------------------------------------------------------- 错误/边界路径（sanitizer 重点）
if [ "$MODE" = "asan" ]; then
    while IFS='|' read -r type expr expect; do
        [ -z "${type:-}" ] && continue
        check_one "$type" "$expr" "$expect"
    done <<'ASAN_CASES'
has|solve([x^2+y=3, x-y=1], [x,y])|解 1
has|solve([x^2+y^2=25, x-y=1], [x,y])|解 1
has|f(x|line 1
has|x^|期望数字
has|1/|期望数字
has|solve(x=1,y)|错误
has|eigenvalues([[1,2],[3]])|矩阵各行的列数必须一致
has|sqrt(-9223372036854775807)|sqrt
ASAN_CASES
fi

# ---------------------------------------------------------------- REPL（含赋值、函数、模式切换）
repl_in='x = 5
x^2
f(t) = t + 1
f(2)
:latex
1/2
:normal
exit
'
if [ -n "$ASAN_PRELOAD" ]; then
    repl_out=$(printf '%s' "$repl_in" | LD_PRELOAD="$ASAN_PRELOAD" "$BIN" 2>&1)
elif [ "$HAS_TIMEOUT" -eq 1 ]; then
    repl_out=$(printf '%s' "$repl_in" | timeout 25 "$BIN" 2>&1)
else
    repl_out=$(printf '%s' "$repl_in" | "$BIN" 2>&1)
fi
repl_rc=$?
repl_ok=1
[ "$repl_rc" -ge 128 ] && repl_ok=0
for needle in '= 25' '= 3' '\frac'; do
    printf '%s' "$repl_out" | grep -qF -- "$needle" || repl_ok=0
done
if [ "$MODE" = "asan" ]; then
    printf '%s' "$repl_out" | grep -qE 'AddressSanitizer|LeakSanitizer|runtime error:' && repl_ok=0
fi
if [ "$repl_ok" -eq 1 ]; then
    pass=$((pass + 1))
else
    printf 'FAIL [repl] 交互/模式切换/Latex 输出\n'
    printf '     %s\n' "$(printf '%s' "$repl_out" | norm | cut -c1-200)"
    fail=$((fail + 1))
fi


# ---------------------------------------------------------------- 命令行选项
ver="$(run_bin --version 2>&1 || true)"   # set -u 下取值，失败也不断脚本
ver="${ver:-}"                            # 兜底：取不到则空串，断言正常报 FAIL
# ---------------- 1.0.x：--version 输出校验（SemVer）----------------
if printf '%s' "$ver" | grep -qE '1\.0\.[0-9]+'; then
    pass=$((pass + 1))
else
    printf 'FAIL [--version] 实际: %s\n' "$(printf '%s' "$ver" | norm)"
    fail=$((fail + 1))
fi
if run_bin --help | grep -qF -- '--precision'; then
    pass=$((pass + 1))
else
    printf 'FAIL [--help] 缺少 --precision 说明\n'
    fail=$((fail + 1))
fi

echo "-----------------------------------------"
printf 'PASS %d   FAIL %d   (%s%s)\n' "$pass" "$fail" "$BIN" "${MODE:+, $MODE}"
[ "$fail" -eq 0 ]
