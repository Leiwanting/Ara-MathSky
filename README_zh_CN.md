# Ara-MathSky

[English](README.md) | **简体中文**

**作者：Laevatain**

**版本：1.0.0（代号 衡）**

> 版本规则：自 1.0.0 起采用 SemVer 2.0.0（MAJOR.MINOR.PATCH）。
> 代号规则：只有 MAJOR（x.0.0）升级才换代号，1.0.0 系列沿用「衡」。
**技术栈：C11 / C 编译器 / libm / libmpfr / libgmp**

Ara-MathSky（简称 AMS）是一个用 C 写的小型符号数学系统。

它读数学记号，建表达式树，然后在这棵树上做符号操作——化简、求导、积分、
因式分解、方程求解、等价性判断。能精确就精确，不能精确就高精度。

这是三部曲里的第一部：

- **AMS** —— Ara-MathSky（数学）← 就是它
- **APS** —— Ara-PhysicSky（物理）
- **ACS** —— Ara-ChemistrySky（化学）

---

## 为什么又造一个 CAS

大多数计算器只给你数。

```
1/2 + 1/3  →  0.8333333333333333
```

Ara-MathSky 处理的是**表达式本身**：

```
1/2 + 1/3        →  5/6              精确分数
x + x            →  2x               符号化简
diff(x^2, x)     →  2x               符号求导
integrate(2x*cos(x^2), x)  →  sin(x^2)
factor(x^2 - 1)  →  (x - 1)(x + 1)
det([[x, 1], [1, x]])  →  x^2 - 1
solve(x^2 - 5x + 6 = 0, x)  →  x = 3, x = 2
eigenvalues([[2, 1], [1, 2]])  →  λ = 3, λ = 1
```

**它遵守的规矩：**

- 写数学，不写代码。`2x`、`2(x+1)`、`sin(x)`——不是 `mul(2, x)`。
- 能精确就精确。`1/2` 就是有理数，不是 `0.5`。
- 默认符号，数值按需。要数就写 `eval(...)`。
- 不发明语法。

---

## 编译

**Debian 13 (trixie) aarch64 / amd64**（已实测依赖齐全）：

```bash
sudo apt install clang libgmp-dev libmpfr-dev make
make CC=clang STRICT=1   # STRICT=1 开全警告，Debian 的 clang-19 吃得下
./ara
```

**ZeroTermux / Termux**：

```bash
pkg install clang make gmp mpfr
make CC=clang            # 不加 STRICT，避免新版 clang 噪音
./ara
```

**其他 Linux / macOS**：`make CC=gcc` 或 `make CC=clang`，缺头文件装 `libgmp-dev` `libmpfr-dev`（macOS 为 `brew install gmp mpfr`）。
运行

依赖：C11 编译器、`libm`、**GMP** 与 **MPFR**（头文件 + 动态库）。
`CC` 默认是 `cc`，可用 `make CC=gcc` / `make CC=clang` 指定。

```bash
# Debian / Ubuntu（装依赖）
sudo apt-get update && sudo apt-get install -y build-essential libgmp-dev libmpfr-dev

# macOS (Homebrew)
brew install gmp mpfr

# 编译，然后启动
make                          # 产出 ./ara
./ara                         # 进入 REPL

# 命令行直接算一条
./ara "integrate(1/sqrt(1-x^2), x)"

# 测试与 sanitizer 构建
make test                     # 103 项
make debug                    # 产出 ./ara_debug（ASan + UBSan + LSan）
make test-asan   # Debian: clang 走 -fsanitize；gcc 需 libasan8（已装）                # 111 项，含错误路径

# 清理
make clean

# 或者一步到位：./build.sh [--run | --test | gcc | clang]
./build.sh --run
```

`make run` 一步编译 + 运行。也可以直接跑 `bash tests/run_tests.sh ./ara`。

### 命令行选项

```bash
./ara                       # REPL，普通输出
./ara --latex               # REPL，LaTeX 输出
./ara --precision 30        # 设置 eval 默认精度（1..100000 位）
./ara --version             # 显示版本号
./ara --help                # 显示帮助
./ara "1 + 2"               # 单条表达式
./ara --latex "1/2 + 1/3"   # 单条表达式，LaTeX 输出
```

### REPL 命令

```
:latex        切换到 LaTeX 输出模式
:normal       切换回普通输出模式
exit          退出
```

---

## 能干什么

### 数与运算

精确整数、GMP 支撑的任意精度有理数、MPFR 支撑的高精度浮点。

```
1 + 2              =>  3
1/2 + 1/3          =>  5/6
2^10               =>  1024
9999999999999999999999999 + 1  =>  10000000000000000000000000
sum(1/k^2, k, 1, 100)          =>  精确分数（不再溢出）
```

**不再溢出。** 有理数用 GMP `mpq_t`。超大整数字面量解析时自动升级成 `N_RAT`。

### 符号化简

```
x + x              =>  2x
2x + 3x            =>  5x
x^2 * x^3          =>  x^5
(x^2)^3            =>  x^6
1 + x              =>  x + 1
```

隐式乘法：`2x`、`2(x+1)`、`(x+1)(x-1)`、`2sin(x)`。

### 常量与函数

常量：`pi`、`e`、`i`（虚数单位）。

```
sin cos tan
asin acos atan
sinh cosh tanh
sqrt exp log ln abs sign
```

### 复数

```
sqrt(-1)           =>  i
sqrt(-4)           =>  2i
i^2                =>  -1
i^4                =>  1
(1 + i)^2          =>  2i
(1 + i)^4          =>  -4
(2 + 3i)*(4 - i)   =>  11 + 10i
factor(x^2 + 1)    =>  (x + i)*(x - i)
eval((2 + 3i)*(4 - i))   =>  11 + 10i
eval(sqrt(-1))           =>  i
```

### 根式化简

```
sqrt(2)            =>  sqrt(2)
sqrt(8)            =>  2sqrt(2)
sqrt(12)           =>  2sqrt(3)
sqrt(1/2)          =>  (1/2)sqrt(2)
sqrt(2/3)          =>  (1/3)sqrt(6)
sqrt(1/4)          =>  1/2
sqrt(4/9)          =>  2/3
```

### 三角恒等式

`pi` 的 24 个十二分点都有精确值；周期性、诱导公式也在默认化简里：

```
sin(pi/6)          =>  1/2
sin(pi/4)          =>  (1/2)sqrt(2)
sin(2pi/3)         =>  (1/2)sqrt(3)
sin(pi/12)         =>  (1/4)(-sqrt(2) + sqrt(6))
sin(7pi/6)         =>  -1/2
sin(pi - x)        =>  sin(x)
cos(x + pi)        =>  -cos(x)
sin(pi/2 - x)      =>  cos(x)
sin(x + 2pi)       =>  sin(x)
sin(x)^2 + cos(x)^2     =>  1
2sin(x)cos(x)           =>  sin(2x)
cos(x)^2 - sin(x)^2     =>  cos(2x)
```

和差化积、降幂、倍角/三倍角走显式函数，不悄悄改变默认化简结果：

```
trigexpand(sin(2x))       =>  (2sin(x))*cos(x)
trigexpand(cos(2x))       =>  cos(x)^2 - sin(x)^2
trigexpand(sin(x+y))      =>  sin(x)*cos(y) + cos(x)*sin(y)
trigexpand(sin(3x))       =>  3sin(x) - 4sin(x)^3
trigreduce(sin(x)^2)      =>  -(1/2)cos(2x) + 1/2
trigreduce(sin(x)^4)      =>  -(1/2)cos(2x) + (1/8)cos(4x) + 3/8
trigreduce(sin(x)^2 + cos(x)^2)  =>  1
trigreduce(sin(a)+sin(b)) =>  2cos((1/2)a - (1/2)b)*sin((1/2)a + (1/2)b)
```

### 指数对数恒等式

```
log(exp(x))        =>  x
exp(log(x))        =>  x
log(e^x)           =>  x
log(x) + log(y)    =>  log(x*y)
log(x) - log(y)    =>  log(x/y)
3log(x)            =>  log(x^3)
```

### 赋值与函数

```
x = 3
x + 1              =>  = 4

f(x) = x^2 + 1
f(2)               =>  = 5
```

### 数值求值（MPFR）

```
eval(pi)           =>  3.14159265358979
eval(pi, 30)       =>  3.14159265358979323846264338328
eval(pi, 50)       =>  3.1415926535897932384626433832795028841971693993751
eval(sqrt(2), 40)  =>  1.41421356237309504880168872420969807857
```

第二个参数是十进制有效数字（默认 15，最大 1000；默认值可用 `--precision` 改）。
支持复数。

### 求和、求积、极限、级数

```
sum(k, k, 1, 10)           =>  55
sum(k^2, k, 1, 10)         =>  385
sum(k^3, k, 1, 100)        =>  25502500     多项式闭式，不逐项加
sum(2^k, k, 0, 10)         =>  2047         等比闭式
sum((k+1)^2, k, 0, 10)     =>  506          自动展开后求闭式
product(k, k, 1, 5)        =>  120
sum(1/k^2, k, 1, 100)      =>  精确分数

limit(sin(x)/x, x, 0)             =>  1
limit((x^2-1)/(x-1), x, 1)       =>  2
limit((1-cos(x))/x^2, x, 0)      =>  1/2
limit(1/x, x, inf)                =>  0
limit((2x^2+3)/(x^2-5), x, inf)  =>  2
limit(2x/(3x+1), x, inf)         =>  2/3
limit(x^3/(x^2+1), x, -inf)      =>  -inf
limit(1/x^2, x, 0)               =>  inf

series(sin(x), x, 0, 5)           =>  x - (1/6)x^3 + (1/120)x^5
series(cos(x), x, 0, 4)           =>  1 - (1/2)x^2 + (1/24)x^4
series(log(x), x, 1, 4)           =>  (x-1) - (1/2)(x-1)^2 + (1/3)(x-1)^3 - (1/4)(x-1)^4
```

### 求导

```
diff(x^2, x)               =>  2x
diff(sin(x), x)            =>  cos(x)
diff(log(x), x)            =>  1/x
diff(abs(x), x)            =>  sign(x)
diff(asin(x), x)           =>  1/sqrt(-x^2 + 1)
diff(sin(2x), x)           =>  2cos(2x)
diff(x^x, x)               =>  (log(x) + 1)*x^x
```

偏导：`diff(expr, x, y, z)`。

### 隐函数与参数方程求导

```
diff_implicit(F, y, x)     → dy/dx = -(∂F/∂x) / (∂F/∂y)
diff_param(x(t), y(t), t)  → dy/dx = (dy/dt) / (dx/dt)
```

```
diff_implicit(x^2 + y^2, y, x)         =>  -x/y
diff_param(t^2, t^3, t)                =>  (3/2)t
```

### 积分

```
integrate(x^2, x)                        =>  (1/3)x^3
integrate(sin(x), x)                     =>  -cos(x)
integrate(1/x, x)                        =>  log(x)
integrate(sin(2x), x)                    =>  (-1/2)cos(2x)
integrate(2x*cos(x^2), x)                =>  sin(x^2)
integrate(log(x), x)                     =>  log(x)*x - x
integrate(x*sin(x), x)                   =>  -cos(x)*x + sin(x)
integrate(1/(x^2 - 1), x)                =>  (1/2)log(x - 1) - (1/2)log(x + 1)
integrate(1/(x*(x+1)), x)                =>  log(x/(x + 1))
integrate(1/(x^2 + 1), x)                =>  atan(x)
integrate(1/(x^2 + 4), x)                =>  (1/2)atan((1/2)x)
integrate(1/(x^2 + 2x + 2), x)           =>  atan(x + 1)
integrate(1/(x^2 + 2x + 5), x)           =>  (1/2)atan((1/2)(x + 1))
```

v2.4：重因子、假分式、三角 / 双曲替换：

```
integrate(1/(x-1)^2, x)                  =>  -1/(x - 1)
integrate(1/(x*(x-1)^2), x)              =>  log(x/(x - 1)) - 1/(x - 1)
integrate(x^2/(x-1)^2, x)                =>  log((x - 1)^2) + x - 1/(x - 1)
integrate((x^2+1)/(x-1), x)              =>  log((x - 1)^2) + (1/2)x^2 + x
partial_fraction(x, (x-1)^2, x)          =>  1/(x - 1) + 1/(x - 1)^2

integrate(1/sqrt(1-x^2), x)              =>  asin(x)
integrate(1/sqrt(1+x^2), x)              =>  log(sqrt(x^2 + 1) + x)
integrate(sqrt(1+x^2), x)                =>  (1/2)sqrt(x^2 + 1)*x + (1/2)log(sqrt(x^2 + 1) + x)
integrate(1/sqrt(4-x^2), x)              =>  asin((1/2)x)
integrate(1/sqrt(x^2+2x+2), x)           =>  log(sqrt(x^2 + 2x + 2) + x + 1)
```

策略：`atan` 形式 → 三角替换 → 部分分式 → 直接规则 → u-替换 →
分部积分（LIATE）。部分分式对重因子用高阶导数精确展开，对假分式先做
多项式长除法；分母次数超过 12 时明确拒答，不会挂起。

### 代数

```
expand((x+1)^2)            =>  x^2 + 2x + 1
factor(x^2 - 1)            =>  (x - 1)*(x + 1)
factor(x^2 + 2x + 1)       =>  (x + 1)^2
factor(x^2 - 5x + 6)       =>  (x - 2)*(x - 3)
factor(x^3 - 1)            =>  (x - 1)*(x^2 + x + 1)
factor(x^3 + 1)            =>  (x + 1)*(x^2 - x + 1)
factor(x^3 - 6x^2 + 11x - 6)  =>  (x - 1)*(x - 2)*(x - 3)
factor(x^4 - 1)            =>  (x - 1)*(x + 1)*(x^2 + 1)
factor(x^2 + 1)            =>  (x + i)*(x - i)
factor(x^2 + 4)            =>  (x - 2i)*(x + 2i)

gcd(x^2 - 1, x - 1, x)     =>  x - 1
poly_div(x^3 - 1, x - 1, x)  =>  商：x^2 + x + 1，余：0
partial_fraction(1, (x-1)(x-2), x)   =>  1/(x - 2) - 1/(x - 1)
```

### 方程求解

```
solve(2x + 3 = 7, x)                    =>  x = 2
solve(x^2 - 5x + 6 = 0, x)              =>  x = 3, x = 2
solve(x^2 + 1 = 0, x)                   =>  x = i, x = -i
solve(x^3 - 6x^2 + 11x - 6 = 0, x)      =>  x = 3, x = 2, x = 1
solve(x^3 - 1 = 0, x)                   =>  x = 1, x = -1/2 ± (√3/2)i
solve(x^3 - 2 = 0, x)                   =>  1.2599...，两个复根
solve((x-1)^3 = 0, x)                   =>  x = 1, x = 1, x = 1
solve(x^5 - x - 1 = 0, x)               =>  五个数值根
```

**策略：**

- 线性 → 精确
- 二次 → 精确（判别式为负时给复根）
- 三次及以上 → 有有理根就精确；否则数值（Durand-Kerner，MPFR 高精度）
- 重根重复列出

**线性方程组：**

```
solve([x + y = 3, x - y = 1], [x, y])              =>  x = 2, y = 1
solve([x + y + z = 6, x - y = 0, z = 2], [x, y, z])  =>  x = 2, y = 2, z = 2
```

**非线性方程组（v2.2）：** 自动判线性，非线性走代入消元，多组解按
「解 1 / 解 2」列出并去重。

```
solve([x*y = 6, x + y = 5], [x, y])    =>  解 1: x = 3, y = 2
                                            解 2: x = 2, y = 3
solve([x^2 = 4, y = x + 1], [x, y])   =>  解 1: x = 2, y = 3
                                            解 2: x = -2, y = -1
solve([x^2 + y^2 = 25, x - y = 1], [x, y])  =>  x = 4, y = 3 / x = -3, y = -4
```

超越方程（如 `sin(x) = 0`）会明确报「不是线性方程」，不再给半截假答案。

### 特征值

```
eigenvalues([[2, 0], [0, 3]])                =>  λ = 3, λ = 2
eigenvalues([[1, 2], [3, 4]])                =>  λ = (1/2)(√33 + 5), λ = (1/2)(-√33 + 5)
eigenvalues([[0, -1], [1, 0]])               =>  λ = i, λ = -i
eigenvalues([[1, 0], [0, 1]])                =>  λ = 1, λ = 1
eigenvalues([[1, 0, 0], [0, 2, 0], [0, 0, 3]])  =>  λ = 1, λ = 2, λ = 3
```

能精确就精确，不能精确数值回退。

### 线性代数

```
[1, 2] + [3, 4]            =>  [4, 6]
dot([1, 2], [3, 4])        =>  11
norm([3, 4])               =>  5
cross([1, 2, 3], [4, 5, 6]) =>  [-3, 6, -3]

[[1, 2], [3, 4]] * [[5, 6], [7, 8]]  =>  [[19, 22], [43, 50]]
transpose([[1, 2], [3, 4]])          =>  [[1, 3], [2, 4]]
identity(2)                          =>  [[1, 0], [0, 1]]
diag([1, 2, 3])                      =>  [[1, 0, 0], [0, 2, 0], [0, 0, 3]]
```

行列式、行最简形、求逆、迹、秩、零空间、矩阵幂：

```
det([[x, 1], [1, x]])                =>  x^2 - 1
rref([[1, 2, 3], [4, 5, 6]])         =>  [[1, 0, -1], [0, 1, 2]]
inverse([[1, 2], [3, 4]])            =>  [[-2, 1], [3/2, -1/2]]
trace([[1, 2], [3, 4]])              =>  5
rank([[1, 2], [2, 4]])               =>  1
nullspace([[1, 2], [2, 4]])          =>  [[-2, 1]]
mat_pow([[1, 2], [3, 4]], 2)         =>  [[7, 10], [15, 22]]
```

线性方程组——向量或矩阵右端项：

```
solve_linear([[1, 1], [1, -1]], [3, 1])            =>  [2, 1]
solve_linear([[1, 1], [1, -1]], [[3, 1], [1, 3]])  =>  [[2, 2], [1, -1]]
```

### 等价性判断

```
verify(x + 1, 1 + x)             =>  true
verify(sin(x)^2 + cos(x)^2, 1)   =>  true
verify(x + 1, x + 2)             =>  false
```

### LaTeX 输出

`--latex` 模式（或 REPL 里 `:latex`）。按 LaTeX 记号输出：

```
1/2 + 1/3              =>  \frac{5}{6}
(x+1)^2                =>  \left(x + 1\right)^{2}
sin(x)                 =>  \sin\left(x\right)
sqrt(x)                =>  \sqrt{x}
[[1,2],[3,4]]          =>  \begin{pmatrix}1 & 2 \\ 3 & 4\end{pmatrix}
alpha + beta           =>  \alpha + \beta
lambda                 =>  \lambda
```

希腊字母变量名（`alpha`、`beta`、`gamma`……`omega`）自动转 LaTeX 命令。

`solve` 和 `eigenvalues` 在 LaTeX 模式下会去重标重数：

```
solve((x-1)^3 = 0, x)
=>  x = 1 \quad (m = 3)
```

---

## 语法

优先级从低到高：

```
=              赋值 / 方程
+ -            加减
* /            乘除（含隐式乘法）
^              幂（右结合）
-              一元负号
```

- 幂用 `^`，右结合：`2^3^2 = 512`
- 除法写 `1/2`、`x/y`
- `x^-2` 打印成 `1/x^2`
- 多参数函数：`f(x, y)`
- 隐式乘法：`2x`、`2(x+1)`、`2sin(x)`
- 向量 `[1, 2, 3]`，矩阵 `[[1, 2], [3, 4]]`
- `#` 到行尾是注释

---

## 错误处理

语法错误报具体行列：

```
line 1, col 5: 期望数字、标识符、'[' 或 '('
```

语义错误（摘录）：

- `未定义的函数 'f'` —— 未定义的**符号**不报错，按符号原样保留
- `除以 0`
- `asin 的定义域是 [-1, 1]` / `log 的定义域是正数`
- `化简步数超限（超过 1000000 步）`
- `积分递归深度超限`
- `不支持的积分形式`
- `矩阵不可逆`
- `方程组有无穷多解（恒等式）`
- `方程组无解（矛盾式）`
- `不是线性方程（系数里仍含 'x'）`
- `非线性方程组无解，或超出代入消元的求解能力`
- `指数过大` / `迭代次数过多` / `阶数必须是 0..64 的整数`
- `identity 的参数必须是 1..256 的整数`

**显式的资源上限**（超限时报错，不会崩溃或挂死）：

| 项 | 上限 |
|---|---|
| 输入单行长度 | 65536 字符 |
| `sum` / `product` 迭代 | 100000 项 |
| `series` 阶数 | 64 |
| `identity` 阶数 | 256 |
| `eval` 精度 | 100000 位 |
| 用户函数递归深度 | 64 层 |
| 整数幂指数 | ±1000000 |

**不再有「整数溢出」错误** —— 有理数是 GMP 支撑的。

REPL 里报错之后不会退出，继续接受输入。

---

## 遇到问题

**`fatal error: 'mpfr.h' file not found`** —— 装 MPFR 和 GMP：
`pkg install libmpfr libgmp`

**`undefined reference to 'mpq_xxx'`** —— 缺 `-lgmp`。已在 `LDLIBS` 里。

**`missing separator`** —— Makefile 里的命令必须以 **Tab** 开头。

**段错误** —— 用 sanitizer 编译，复现：

```bash
make debug
./ara_debug
```

ASan 会指出具体行号。

---

## 项目结构

```
ara-mathsky/
├── build.sh                一键编译 / 启动
├── Makefile
├── LICENSE                  AGPL-3.0-only 许可全文
├── README.md
├── README_zh_CN.md
├── CHANGELOG.md
├── CHANGELOG_zh_CN.md
├── .gitignore
├── .github/
│   └── workflows/ci.yml     gcc + clang CI
├── tests/
│   └── run_tests.sh         回归测试
└── src/
    ├── node.{h,c}          表达式树
    ├── number.{h,c}        有理数（GMP mpq_t）
    ├── lexer.{h,c}         词法
    ├── parser.{h,c}        递归下降
    ├── simplify.{h,c}      化简器框架
    ├── rules.{h,c}         函数化简规则
    ├── order.{h,c}         表达式排序
    ├── print.{h,c}         树 → 数学记号（普通 / LaTeX）
    ├── env.{h,c}           变量环境
    ├── function.{h,c}      函数表
    ├── diff.{h,c}          求导
    ├── integrate.{h,c}     积分
    ├── implicit.{h,c}      隐函数求导
    ├── param.{h,c}         参数方程求导
    ├── expand.{h,c}        多项式展开
    ├── factor.{h,c}        因式分解
    ├── poly.{h,c}          多项式除法与 GCD
    ├── partial.{h,c}       部分分式分解
    ├── series.{h,c}        泰勒级数
    ├── solve.{h,c}         方程求解 + 特征值
    ├── det.{h,c}           行列式
    ├── rref.{h,c}          行最简形
    ├── linear.{h,c}        线性方程组、求逆、秩、零空间
    ├── error.{h,c}         错误处理（longjmp）
    ├── cleanup.{h,c}       一轮计算的统一回收
    ├── sum.{h,c}           求和闭式
    ├── nonlinear.{h,c}     非线性方程组
    ├── limit.{h,c}         符号极限
    ├── trig.{h,c}          trigexpand / trigreduce
    ├── main.c              入口
    └── ...
```

### 节点类型

```
N_INT      整数（long long）
N_RAT      有理数（GMP mpq_t）
N_REAL     浮点
N_SYM      符号
N_CONST    常量（pi、e、i）
N_FUNC     内置函数
N_ADD      加法
N_MUL      乘法
N_POW      幂
N_EQ       赋值 / 等式
N_CALL     用户函数调用
N_FUNC_DEF 用户函数定义
N_VECTOR   向量
N_MATRIX   矩阵
```

---

## 实现细节

**数。** 有理数是 GMP `mpq_t`。超大整数字面量解析时升级成 `N_RAT`。
MPFR 用于高精度十进制 `eval`。

**复数。** `i` 是常量节点。`i^k` 规则在 `simplify_pow` 和 `simplify_mul` 里。
`factor` 能把 `x^2 + a^2` 拆成 `(x - ai)(x + ai)`（`a` 是完全平方时）。
`eval` 用一对 `mpfr_t`（实部、虚部）处理复数。

**级数。** 任意点泰勒展开：反复求导、代入、除 `n!`、乘 `(x - a)^n`、累加。

**因式分解。** 差平方、完全平方、二次三项式（判别式 ≥ 0 且完全平方），
然后对三次及以上用有理根定理。判别式为负且 `sqrt(-D)` 是有理数时也能拆
复根。

**积分。** 顺序：`atan` 形式 → 部分分式 → 直接规则 → u-替换 → 分部积分
（LIATE）。`atan` 形式处理 `1/(a x² + b x + c)`（判别式为负），配方后给
`(num/a) * (1/k) * atan(u/k)`。

**方程求解。** 线性、二次（含复根精确解）、三次及以上（有有理根就精确；
否则 Durand-Kerner 数值求根）、线性方程组。重根按重数重复列出。

**特征值。** 算 `det(A - λI)`，再解得到的多项式方程。复用 `det` 和 `solve`。

**打印模式。** 普通数学记号或 LaTeX。运行时切换：`--latex`、`:latex` /
`:normal`。

**内存。** 节点都是 `malloc`；`node_free` 递归释放；`simplify` 吃掉旧树、
返回新树。错误用 `longjmp`。有理数由 GMP 管理。已过 ASan / UBSan /
LeakSanitizer 验证。

---

## 路线

```
v0.1 – v0.8   基础                       ✅
v1.0          数学核心                    ✅
v1.0.1        稳定性修复                  ✅
v1.0.2        错误恢复、边界保护           ✅
v1.1          微积分进阶                  ✅
v1.2          高精度浮点（MPFR）           ✅
v1.3          代数                        ✅
v1.3.1        稳定性修复                  ✅
v1.4          线性代数                    ✅
v1.5          GMP 有理数、复数、
              sum/product/limit          ✅
v1.6          大整数、级数、因式分解
              有理根、积分部分分式、
              复数值求值                  ✅
v2.0          方程求解                    ✅
v2.1          LaTeX 模式、命令行选项、
              特征值、atan 形式积分、
              复根因式分解、根式化简       ✅
v2.2          非线性方程组、符号求和闭式、
              错误路径统一回收、边界加固   ✅
v2.3          符号极限、三角恒等式（pi 十二分点/
              诱导公式/和差化积/降幂）、
              多项式幂修复、LICENSE + CI  ✅
v2.4          重因子部分分式、假分式长除法、
              三角 / 双曲替换、负分母有理数修复、
              积分复杂度保护              ✅
1.0.0         起用 SemVer；simplify 接入分发表；
              limit 1^inf 空指针段错误修复
              ((1+1/x)^x -> e)            ✅
```

---

## 更新日志

见 [CHANGELOG_zh_CN.md](CHANGELOG_zh_CN.md)。

---

## Ara Sky 三部曲

AMS 成熟之后，物理和化学跟上。都是 `Ara-` 前缀，`-Sky` 后缀。

### Ara-PhysicSky (APS)

物理语言，建在 AMS 之上。加单位、量纲分析、向量、物理常量、物理专用函数。

### Ara-ChemistrySky (ACS)

化学语言，建在前两层之上。加元素周期表、分子式解析、化学方程配平、
摩尔计算、平衡与热力学。

每层建立在前一层之上。

---

## 已知限制

- 树里的**整数**是 `long long`，但超过 `LLONG_MAX` 的字面量解析时自动
  升级成 `N_RAT`。
- 复数只支持符号形式（`eval` 里支持值）。
- **极限** 优先走符号求解：精确代入、0/0 洛必达、±inf 次数比较。
  含 sin/log 等非有理式时回退数值逼近，并明确标注「（数值近似）」；
  双侧异号发散会明确拒答，不给单侧假答案。
- 三角恒等式：特殊角与周期性诱导公式在默认化简里；和差化积、
  降幂、倍角/三倍角由显式的 `trigexpand` / `trigreduce` 提供。
- `factor`：三次以上处理有理根，二次判别式为负且 `sqrt(-D)` 有理时
  给复根。高次复数因式分解还没做。
- `integrate`：已覆盖 `atan` 形式、`sqrt(二次式)` 的三角 / 双曲替换、
  重因子部分分式（重数上限 8）与假分式长除法。分母次数超过 12、
  假分式的分子不是多项式、以及不可约高次分母会明确拒答，不猜答案。
- 非线性方程组用代入消元，不是完备的 Gröbner 基：超越方程、
  高次一般系统会明确报「无解或超出能力」，不会给近似假答案。
- 符号求和闭式覆盖多项式与等比型；其余形式回退逐项迭代
  （上限 100000 项）。
- `eval` 精度、`series` 阶数、`identity` 阶数、`sum` 迭代次数、
  输入长度与用户函数递归深度均有明确上限，超限时报错而非崩溃。
- 高次方程数值回退用 Durand-Kerner，重根可能带极小的虚部。
- 积分器有明确的复杂度上限（递归深度、表达式规模、分母次数），
  病态输入会快速报错而不是挂起。

---

## 许可

**GNU AGPL-3.0-only（GNU Affero General Public License v3.0，仅第 3 版）**

本项目以 GNU AGPL 第 3 版授权，不接受"或更新版本"（SPDX: `AGPL-3.0-only`）。

```
Copyright (c) 2026 Laevatain

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU Affero General Public License as published
by the Free Software Foundation, version 3.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU Affero General Public License for more details.

You should have received a copy of the GNU Affero General Public License
along with this program.  If not, see <https://www.gnu.org/licenses/>.
```

要点（不构成法律意见，以 LICENSE 全文为准）：

- 可自由使用、修改、分发，含商业用途；
- **网络交互即分发**：若你把修改后的本程序运行为他人可通过网络访问的服务，
  必须向这些用户提供**对应源码**（AGPL 第 13 条，这是它区别于 GPL 的关键）；
- 修改版须标注改动、整体仍以 AGPL-3.0 授权，不得转为闭源；
- 保留版权声明与许可全文；不附带任何担保。

Ara Sky 三部曲（Ara-MathSky、Ara-PhysicSky、Ara-ChemistrySky）采用同一许可。
旧版曾使用的 AOL-1.0 已废弃，统一改为 AGPL-3.0-only。

---

## 联系

- 项目：Ara-MathSky
- 作者：Laevatain
- 系列：Ara Sky（AMS / APS / ACS）