## [1.0.1] - 2027-01-02 —— 代号 衡

内部清理版本，无对外行为变更。

- 移除 `tends_to_zero` 中只写不读的死变量 `consts`。
- 移除未被调用的静态函数 `tends_to_zero` / `tends_to_inf`（1^∞ 重构后已被取代）。
- Makefile：修正编译规则中 `-o` 前缺失的空格。
- tests/run_tests.sh：`set -u` 下为 `--version` 取值加兜底；版本断言改为匹配 1.0.x。

# 更新日志

本文件记录 Ara-MathSky 的所有重要改动。

格式基于 [Keep a Changelog](https://keepachangelog.com/zh-CN/1.1.0/)，
版本号采用 `v主.次[.修订]`，可附带代号。

---


## v2.5（代号 衡）

代号规则变更：只有 MAJOR（x.0.0）升级才换代号。v2.4 的「溯」并入「衡」，
所有 2.x.y 版本统一使用「衡」。

### 变更
- `solve` 数值回退现在会还原简单有理数，`1/3` 不再打印成 `0.3333333333`。
- 重根的假虚部消除：虚部低于容差时按纯实数输出。

### 修复
- `node_from_mpfr_rational` 原先调用了不存在的 `node_div`，语法树 API 没有该函数，
  已改用 `node_rat_si`。
- 清理 solve.c 的未使用变量与隐式声明警告。
## [1.0.0] - 2027-01-01 —— 代号 衡

首个 SemVer 正式版。版本号从 `v2.5` 重置为 `1.0.0`，此后严格遵循
[SemVer 2.0.0](https://semver.org/lang/zh-CN/)（`MAJOR.MINOR.PATCH`）。
代号规则不变：只有 MAJOR 升级才换代号，故 1.x.y 沿用「衡」。


- **许可变更**：由自撰的 AOL-1.0 改为 **GNU AGPL-3.0-only**（SPDX `AGPL-3.0-only`），
  三部曲统一适用；AOL-1.0 废弃。注意 AGPL 第 13 条：网络提供服务须向用户提供对应源码。

### 新增
- `simplify` 接入主分发表，可作为命令直接调用。
  `simplify(sin(pi-x))` → `sin(x)`，`simplify(x+x)` → `2x`。

### 修复
- `limit` 的 `1^∞` 判定：对 `2^x`、`x^x`、`x^(1/x)` 等被误入 `1^∞` 处理路径
  的式子，`peel_base_minus_one` 返回空指针未拦截，继续解引用导致段错误。
  现在加空指针检查直接返回，交给后续逻辑处理，不再崩溃。
  - `(1+1/x)^x` → `e`，`(1+2/x)^x` → `exp(2)`，`(1-1/x)^x` → `exp(-1)`，
    `(1+1/x^2)^x` → `1`。
  - `2^x`、`x^x` 等真正趋于 ∞ 的式子现在报「未能符号判定」而非崩溃。
- 清理 `limit.c` 中 `tends_to_inf` 里 `return` 之后的死代码。

### 已知问题
- `tends_to_inf` 目前只定义未被调用；接入 `limit_at_infinity` 会产生互相
  递归死循环，已回退，留待后续版本处理。

## [未发布]

暂无。

---

## [2.4] - 2026-12-09 —— 代号 溯

### 新增

- `integrate` 支持 **三角 / 双曲替换**：处理 `C·sqrt(q)^e`（`e = ±1`，
  `q` 是关于积分变量的二次式）。用统一的配方公式覆盖四种情形：
  `a<0 且 K2<0` 走 `asin`（圆型），`a>0` 走 `log`（含 `x²−1`）。
  例：`integrate(1/sqrt(1-x^2), x)` → `asin(x)`，
  `integrate(1/sqrt(1+x^2), x)` → `log(sqrt(x^2 + 1) + x)`，
  `integrate(sqrt(4-x^2), x)` → `(1/2)sqrt(-x^2 + 4)*x + 2asin((1/2)x)`，
  `integrate(1/sqrt(x^2+2x+2), x)` → `log(sqrt(x^2 + 2x + 2) + x + 1)`。
- `partial_fraction` 与积分器支持 **重线性因子**（重数上限 8），改用精确的
  高阶导数 `A_{i,k} = G_i^{(m_i−k)}(r_i)/(m_i−k)!`，不再用旧版在重根处
  会除以 0 的留数公式。
- **假分式**先做多项式长除法：
  `integrate((x^2+1)/(x-1), x)` → `log((x-1)^2) + (1/2)x^2 + x`。
- 线性因子统一归一化成首一形式，`factor` 给出的
  `(x−1)^2·(−x+1)^2` 不再让分解整体失败。
- 积分器加明确复杂度上限：递归深度 16、表达式规模 1200 节点、
  分母次数 12。`integrate(1/(x^100-1), x)` 这类病态输入现在快速报
  「不支持的积分形式」，不会卡在 `factor` 里。
- 两份 README 的「编译与运行」补齐 GMP/MPFR 依赖说明与完整的
  编译 / 启动 / 测试命令。
- 回归测试从 79/87 条扩到 103/111 条。

### 修复

- `mpq_set_si` 的分母参数是 **unsigned long**。传负数（如
  `node_rat_si(1, -1)`）会得到 `2^64−1`，在重因子积分里表现为
  `1/18446744073709551615` 这种垃圾系数。`rat_set_si` 与
  `node_rat_si` 现在把符号挪到分子，并用无溢出的取绝对值。
- 普通模式打印器在 `−1` 系数遇上分母时会把分子 `1` 丢掉，输出
  非法的 `-/x`。现在 `-1/x` 正确打印。
- `try_partial_fractions` 以前用 `expr·factor(den)` 构造分子，化简器
  未必能约干净，代入极点就会假性除以 0；现在按语法层拆分分子 /
  分母，`integrate(1/(x^2-1), x)` 恢复正常。
- 非首一 / 高次分母会绕进很慢的分部积分递归。现在先用轻量的语法层
  次数探测拦截，再决定是否调用昂贵的 `factor`。

### 变更

- 版本号改为 `v2.4`（代号 溯）。
- 积分策略顺序：`atan` → 三角替换 → 部分分式 → 直接规则 → u-替换 →
  分部积分（LIATE）。
- `integrate(1/(2x-1), x)` 现在给 `(1/2)log(x - 1/2)`（首一形式），
  与此前的 `(1/2)log(2x - 1)` 相差一个常数，数学等价。

---

## [2.3] - 2026-12-09 —— 代号 衍

### 新增

- 符号 `limit`：精确代入、0/0 型洛必达（最多 4 轮）、±inf 次数比较、
  偶重极点 ±inf 判定。含 sin/log 等非有理式时回退数值逼近并明确标注
  「（数值近似）」；双侧异号发散明确拒答，不给单侧假答案。
  `limit((x^2-1)/(x-1), x, 1)` → `2`，`limit(sin(x)/x, x, 0)` → `1`，
  `limit(2x/(3x+1), x, inf)` → `2/3`。
- `pi` 的 24 个十二分点全部给精确值（含 15°，如
  `sin(pi/12)` → `(√6−√2)/4`）；周期性、诱导公式进默认化简
  （`sin(pi−x)` → `sin(x)`，`cos(x+pi)` → `−cos(x)`）。
- 新函数 `trigexpand(expr)`：和角 / 倍角 / 三倍角展开，
  如 `trigexpand(sin(3x))` → `3sin(x) - 4sin(x)^3`。
- 新函数 `trigreduce(expr)`：降幂与和差化积，迭代到稳定。
  `trigreduce(sin(x)^4)` → `-(1/2)cos(2x) + (1/8)cos(4x) + 3/8`；
  半角 `sin(x/2)^2` → `-(1/2)cos(x) + 1/2`。
- `tan` 在 `pi/2` 的奇数倍处明确报定义域错误。
- 补 `LICENSE`（AOL-1.0）、`.gitignore` 与 GitHub Actions CI
  （gcc 全套含 ASan/UBSan/LSan，clang 构建 + 测试）。
- 回归测试从 46/54 条扩到 79/87 条。

### 修复

- `poly_from_expr` 把 `(x+1)^2` 这类「任意多项式底数的非负整数幂」
  当成常数项，导致 `gcd((x+1)^2, x+1, x)` 返回 `1`。现改为真正的
  多项式幂，并加 256 次上限保护。
- `solve` 的 Durand-Kerner 清理循环只清了 `coeffs[0..deg-1]`，而
  `extract_mpfr_coeffs` 实际初始化了 `coeffs[0..deg]`（差一）。漏掉的
  登记项随栈帧失效，`cleanup_round` 再对失效栈内存 `mpfr_clear` →
  段错误。复现：`solve((x+1)^4 = 0, x)`。这是潜伏问题，多项式幂修复后
  表达式走数值回退才首次暴露。
- `test-asan` 以前无条件把 `$(CC) -print-file-name=libasan.so` 的返回值
  塞进 `LD_PRELOAD`，clang / 非 GCC 工具链下该文件可能并不存在。
  现在只在文件真实存在时预加载。
- 文档漂移：核对了 `solve((x-1)^3 = 0, x)` 示例与「重根」描述，
  与实测输出保持一致。

### 变更

- 版本号改为 `v2.3`（代号 衍）。
- `limit` 改用 `print_expr` 输出精确表达式，不再是 `printf("%.10g")`。

---

## [2.2] - 2026-12-01 —— 代号 衡

### 新增

- 符号求和闭式（`sum`）：多项式（最高 24 次）用 Faulhaber 公式，
  等比型 `c·r^k` 用等比数列公式，全部走 GMP 有理数精确计算；
  其余形式回退到精确逐项迭代。`sum(k^3, k, 1, 100)` 直接得 `25502500`，
  不再跑 100 轮化简。
- 非线性方程组求解（`solve`）：先判线性，非线性走代入消元，
  带根校验、回代、按变量顺序输出与解集去重；多组解以「解 1 / 解 2」列出。
- 十进制小数按精确有理数解析（`1.5 + 2.25` → `15/4`）。
- 一轮计算的统一回收（`cleanup.{h,c}`）：节点、临时 GMP/MPFR 数值与
  原始内存分配时登记、持久化时脱离，正常返回和 `longjmp` 报错都能兜底回收。
- 回归测试 `tests/run_tests.sh`，配套 `make test` / `make test-asan`。

### 修复

- `eval` 求有理数时先经 `mpq_get_d` 压成 double，第 17 位往后全是垃圾；
  改为直接 `mpfr_set_q`。
- `cos²u − sin²u`、`log(x) − log(y)` 规则用 `mpq_cmp_ui` 传了负数
  （无符号），一直不生效；改用 `mpq_cmp_si`。
- `series` 的阶乘是 `long long`，21! 起溢出成负数；改用 GMP 有理数累乘。
- `abs` 大整数被 `mpz_get_si` 截断；`sqrt` 循环里 `k*k` 溢出、
  对 `LLONG_MIN` 取负是未定义行为。
- `2^LLONG_MIN` 会在 GMP 内部直接中止；现在报「指数过大」。
- `identity(n)` 把 `long long` 直接强转 `int`（10^12 变 0）；
  `eval` 精度、`series` 阶数、`--precision` 也有同类窄化问题。
- `sum` / `product`：迭代上限差一、极端上下限的减法溢出、
  每次迭代泄漏一个 `node_int`。
- `solve(sin(x)=0, x)` 与非线性方程组会静默返回仍含未知量的表达式；
  现在明确报错。
- `simplify_add` 插入排序浅拷贝了内嵌 `mpq_t` 的 `TermSort`，
  导致重复 `mpq_clear`；改为整元素交换，并在搬动时同步迁移登记项。
- `try_arctan_form` 漏掉一个 `Rational`；多条错误路径泄漏节点、
  token 列表与字符串，现由统一回收层覆盖。
- 用户函数递归无深度上限；REPL 用固定 1024 字节缓冲（改 `getline` 并加长度上限）；
  非法字符会报两条错并泄漏 token 列表。
- `rref` 可能读未初始化的 `rows`/`cols`；复数输出里 `-i` 分支永远不可达。
- REPL 里定义变量/函数后，节点在轮末被回收，下一次输入变成悬空指针。
- 版本串、横幅、`--version`、README/Makefile 里的文件名互相对不上；
  `runbg` 目标改名 `run-debug`。

### 变更

- 版本号改为 `v2.2`（代号 衡）；`CC` 默认 `cc`，不再硬编码 `clang`。
- 新增 `make test` 与 `make test-asan`；ASan 目标只对被测二进制预加载运行时。
- 显式上限：输入 65536 字符、`sum` 100000 次迭代、`series` 阶数 64、
  `identity` 256、`eval` 100000 位、用户函数递归 64 层、整数幂指数 ±1000000。

---

## [2.1] - 2026-09-27 —— 代号 珩

### 新增

- LaTeX 输出模式（`print_latex`），运行时可通过 `--latex` 命令行选项
  或 REPL 命令 `:latex` / `:normal` 切换。
- 希腊字母符号自动转 LaTeX 命令
  （`alpha` → `\alpha`，`lambda` → `\lambda`，……，`omega` → `\omega`）。
- 命令行选项：`--version`、`--help`、`--precision N`。
- `eigenvalues(matrix)` —— 算 `det(A - λI) = 0`，再解它。
  能精确就精确，否则用 Durand-Kerner 数值回退。
- LaTeX 模式下 `solve` 和 `eigenvalues` 会去重并标重数 `(m = n)`。
- `integrate`：`1/(a·x² + b·x + c)`（判别式为负）→ `atan` 形式
  （配方）。
  例：`integrate(1/(x^2 + 2x + 2), x)` → `atan(x + 1)`。
- `factor`：判别式为负且 `sqrt(-D)` 为有理数的二次 → 复根。
  例：`factor(x^2 + 1)` → `(x + i)*(x - i)`。
- `sqrt` 有理数：分母有理化。
  例：`sqrt(1/2)` → `(1/2)sqrt(2)`，`sqrt(2/3)` → `(1/3)sqrt(6)`。

### 修改

- 版本字符串带上代号：`Ara-MathSky v2.1 珩`。
- `integrate.c` 里的 `rat_*` 用法改成 GMP 写入目标风格。

### 修复

- `sqrt` 参数为 `N_RAT` 时以前不化简。
- 版本字符串、REPL 欢迎语、`--version` 输出统一。

---

## [2.0] - 2026-09-27 —— 方程求解

### 新增

- `solve(equation, var)` —— 解单个方程：
  - 线性：精确
  - 二次：精确，判别式为负时给复根
  - 三次及以上：有有理根就精确，否则数值
    （Durand-Kerner + MPFR 高精度）
  - 重根按重数重复列出
- `solve([eq1, eq2, ...], [x, y, ...])` —— 线性方程组。

### 修复

- `factor`：`try_diff_squares` 里系数和底数配对错误
  （`x^2 - 4` 曾被拆成 `(x - 1)*(2x - 1)`）。
- `solve`：判次数前先展开 F，`(x-1)^2(x-2) = 0` 现在能解。
- `solve_quadratic_roots`：重根返回 2 个。

---

## [1.6] - 2026-09-26 —— 大整数、级数、因式分解、积分、复数值求值

### 新增

- 超大整数字面量解析时升级为 `N_RAT`。
  `9999999999999999999999999 + 1` 现在可用。
- `series(expr, var, point, order)` —— 任意点泰勒展开。
- `factor`：三次及以上用有理根定理。
- `integrate`：部分分式。
- `eval`：复数值。

### 修改

- `rat_to_node`：不再把大整数截断成 `long`。
- `Makefile`：`.o` 增量编译、`-MMD -MP` 依赖跟踪、`LDFLAGS` 分离、
  `run` / `runbg` 目标。

### 修复

- `factor_rec`：修复递归分解时的双重释放。
- `factor`：`factor_rec` 前 clone `e`（修复 use-after-free）。
- `integrate`：部分分式分子计算修正。
- `integrate`：分母多个负指数因子。

---

## [1.5] - 2026-09-25 —— GMP 有理数、复数、sum / product / limit

### 新增

- 有理数改用 GMP `mpq_t`。任意精度，不溢出。
- 常量 `i`（虚数单位）。
- `i^k` 化简规则：`i^0 = 1`、`i^1 = i`、`i^2 = -1`、`i^3 = -i`。
- `sqrt(-1)` → `i`，`sqrt(-4)` → `2i`。
- `sum(expr, var, low, high)` —— 精确累加。
- `product(expr, var, low, high)` —— 精确累乘。
- `limit(expr, var, target)` —— 数值逼近，支持 `inf` / `-inf`。

### 修改

- `rat_*` API 从「返回值」改成「写入目标」
  （GMP `mpq_t` 是数组类型，不能赋值）。
- 所有「整数溢出」错误移除。

### 修复

- `simplify_mul`：`i^k` 贡献先并入 `prod` 再放系数。
- `rref`：归一化步骤不再留下悬空指针。

---

## [1.4] - 2026-09-24 —— 线性代数

### 新增

- `det(matrix)` —— 行列式。
- `rref(matrix)` —— 行最简形。
- `solve_linear(A, b)` —— 解 `A·x = b`（`b` 是向量）或 `A·X = B`
  （`b` 是矩阵）。
- `inverse(matrix)` —— 矩阵求逆。
- `trace(matrix)` —— 矩阵的迹。
- `rank(matrix)` —— 矩阵的秩。
- `nullspace(matrix)` —— 零空间的一组基。
- `mat_pow(matrix, n)` —— 整数矩阵幂（负指数先求逆）。
- `diag(vector)` —— 向量转对角阵。
- 向量 / 矩阵加法、数乘、矩阵乘法。
- `dot`、`norm`、`cross`。
- `transpose`、`identity`。

### 修改

- `det`：`n ≤ 4` 走拉普拉斯展开，`n > 4` 走高斯消元 `O(n³)`。
- `node_is_zero` / `node_is_one` 提到 `node.h` / `node.c`。
- `Makefile`：release 用 `-Wall -Wextra -Werror`；
  `make debug` 用 ASan + UBSan + LeakSanitizer。

### 修复

- `rref`：消元时的 use-after-free。
- `main.c`：所有 `simplify(x); node_free(x);` 调用点的双重释放。
- `node_clone`：`N_FUNC_DEF` 分支原来返回 `NULL`。
- `factor`：二次三项式检测丢掉了每项的符号。

---

## [1.3.1] - 2026-09-23 —— 稳定性修复

### 修复

- 符号命令不代入全局变量。
- 自引用赋值报错：`x = x + 1`。
- 函数定义释放原始 body。
- `diff_implicit` 完整 clone `F`。
- `node_compare_struct` 的 `N_RAT` 比较用 `__int128` 防溢出。
- `rat_make` 处理 `LLONG_MIN`。
- `rat_pow` 处理指数为 `LLONG_MIN`。
- `node_same` 支持 `N_FUNC_DEF`。
- `integrate` 递归深度上限 100。
- `integrate` 临时变量名带计数器。

### 修改

- `env.c` 的本地 clone 改用 `node_clone`。

---

## [1.3] - 2026-09-23 —— 代数

### 新增

- `expand(expr)`。
- `factor(expr)` —— 差平方、完全平方。
- `gcd(P, Q, x)` —— 多项式 GCD。
- `poly_div(P, Q, x)` —— 多项式除法。
- `partial_fraction(P, Q, x)` —— 部分分式分解。

### 修改

- `verify` 里先展开再比较。
- `node_clone` 和 `node_same` 提到 `node.h` / `node.c`。
- `simplify_add` 合并同类项改成排序 + 线性扫描。
- `print.c` 统一：负号、分数括号处理。

---

## [1.2] - 2026-09-22 —— 高精度（MPFR）

### 新增

- `eval(expr, digits)` —— 十进制位数，默认 15，最大 1000。
- 内部用 MPFR。
- `pi`、`e` 按高精度计算。

### 修改

- `eval` 不再限制指数为整数。
- `Makefile` 链接 `-lmpfr -lgmp`。

---

## [1.1] - 2026-09-22 —— 微积分进阶

### 新增

- `diff(expr, x, y, z)` —— 多变量偏导。
- `diff_implicit(F, y, x)`。
- `diff_param(x(t), y(t), t)`。
- 隐式乘法：`2x`、`2(x+1)`、`(x+1)(x-1)`、`2sin(x)`、`2pi`。

### 修复

- 函数参数屏蔽全局变量。
- 展平 `Mul(c, Mul(...))`。

---

## [1.0.2] - 2026-09-21 —— 错误恢复与边界保护

### 新增

- `error_throw` 用 `longjmp` —— REPL 报错不退出。
- 化简步数上限（100 万）。
- 空输入跳过。
- 定义域检查：`sqrt`、`log`、`asin`、`acos`。
- 三角恒等式检测加快速筛选。
- 空参数列表报错。

### 修改

- 所有 `exit(1)` 改成 `error_throw`。
- `node_clone` 提到 `node.h` / `node.c`。

### 修复

- 修 4 处内存泄漏（eval、diff、integrate、verify）。
- 整数溢出改成报错，不再用 Infinity。
- `realloc` 用临时变量接。

---

## [1.0] - 2026-09-21 —— 数学核心

### 新增

- 三角、对数、abs / sign 恒等式。
- `integrate`。
- `verify`。
- `diff` 扩展：`f^g`、`abs`、反三角。

---

## [0.8] - 2026-09-20 —— 排序 + 三角恒等式

## [0.7] - 2026-09-20 —— `diff`

## [0.6] - 2026-09-19 —— 浮点 + `eval`

## [0.5] - 2026-09-19 —— 初等函数、常量

## [0.4] - 2026-09-18 —— 用户函数

## [0.3] - 2026-09-18 —— 变量

## [0.2] - 2026-09-17 —— 有理数、符号、化简

## [0.1] - 2026-09-17 —— 整数、四则、幂