# Ara-MathSky

**English** | [简体中文](README_zh_CN.md)

**Made by Laevatain**

**Version: 1.0.1 (codename 衡)**

> Versioning: SemVer 2.0.0 (MAJOR.MINOR.PATCH) starting from 1.0.0.
> Codename policy: a codename changes only on a MAJOR bump (x.0.0). The 1.0.0 line keeps the codename 衡.
**Stack: C11 / C compiler / libm / libmpfr / libgmp**

Ara-MathSky (AMS for short) is a small symbolic math system written in C.

It reads math notation, builds an expression tree, and does symbolic work on it —
simplify, differentiate, integrate, factor, solve, check equivalence. Numbers
stay exact when they can, and go high-precision when they can't.

It's the first of three planned projects:

- **AMS** — Ara-MathSky (math) ← this one
- **APS** — Ara-PhysicSky (physics)
- **ACS** — Ara-ChemistrySky (chemistry)

---

## Why another CAS?

Most calculators only give you numbers.

```
1/2 + 1/3  →  0.8333333333333333
```

Ara-MathSky works on the *expression*:

```
1/2 + 1/3        →  5/6              exact fraction
x + x            →  2x               symbolic simplify
diff(x^2, x)     →  2x               symbolic derivative
integrate(2x*cos(x^2), x)  →  sin(x^2)
factor(x^2 - 1)  →  (x - 1)(x + 1)
det([[x, 1], [1, x]])  →  x^2 - 1
solve(x^2 - 5x + 6 = 0, x)  →  x = 3, x = 2
eigenvalues([[2, 1], [1, 2]])  →  λ = 3, λ = 1
```

**The rules it plays by:**

- Write math, not code. `2x`, `2(x+1)`, `sin(x)` — not `mul(2, x)`.
- Keep it exact. `1/2` is a rational, not `0.5`.
- Symbolic first, numeric on demand. `eval(...)` is when you want numbers.
- No invented syntax.

---

## Build

**Debian 13 (trixie)**:

```bash
sudo apt install clang libgmp-dev libmpfr-dev make
make CC=clang STRICT=1
./ara
```

**ZeroTermux / Termux**: `pkg install clang make gmp mpfr && make CC=clang`

**Others**: `make CC=gcc`, needs `libgmp-dev` + `libmpfr-dev`.
 & run

Dependencies: a C11 compiler, `libm`, **GMP** and **MPFR** (headers + shared
libraries). `CC` defaults to `cc`; override with `make CC=gcc` or `make CC=clang`.

```bash
# Debian / Ubuntu (install dependencies)
sudo apt-get update && sudo apt-get install -y build-essential libgmp-dev libmpfr-dev

# macOS (Homebrew)
brew install gmp mpfr

# Build, then run
make                          # produces ./ara
./ara                         # start the REPL

# One expression from the command line
./ara "integrate(1/sqrt(1-x^2), x)"

# Tests and sanitizer build
make test                     # 103 checks
make debug                    # produces ./ara_debug (ASan + UBSan + LSan)
make test-asan                # 111 checks, including error paths

# Clean
make clean

# Or one step: ./build.sh [--run | --test | gcc | clang]
./build.sh --run
```

`make run` builds and runs in one step. You can also run
`bash tests/run_tests.sh ./ara` directly.

### Command-line options

```bash
./ara                       # REPL, normal output
./ara --latex               # REPL, LaTeX output
./ara --precision 30        # set default eval precision (1..100000 digits)
./ara --version             # print version and exit
./ara --help                # print usage and exit
./ara "1 + 2"               # single expression
./ara --latex "1/2 + 1/3"   # single expression, LaTeX output
```

### REPL commands

```
:latex        switch to LaTeX output mode
:normal       switch back to normal output mode
exit          quit
```

---

## What it can do

### Numbers

Exact integers, GMP-backed arbitrary-precision rationals, MPFR-backed
high-precision floats.

```
1 + 2              =>  3
1/2 + 1/3          =>  5/6
2^10               =>  1024
9999999999999999999999999 + 1  =>  10000000000000000000000000
sum(1/k^2, k, 1, 100)          =>  exact fraction (no overflow)
```

**No overflow.** Rationals are GMP `mpq_t`. Huge integer literals are promoted
to `N_RAT` at parse time.

### Symbolic simplification

```
x + x              =>  2x
2x + 3x            =>  5x
x^2 * x^3          =>  x^5
(x^2)^3            =>  x^6
1 + x              =>  x + 1
```

Implicit multiplication: `2x`, `2(x+1)`, `(x+1)(x-1)`, `2sin(x)`.

### Constants and functions

Constants: `pi`, `e`, `i` (imaginary unit).

```
sin cos tan
asin acos atan
sinh cosh tanh
sqrt exp log ln abs sign
```

### Complex numbers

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

### Square-root simplification

```
sqrt(2)            =>  sqrt(2)
sqrt(8)            =>  2sqrt(2)
sqrt(12)           =>  2sqrt(3)
sqrt(1/2)          =>  (1/2)sqrt(2)
sqrt(2/3)          =>  (1/3)sqrt(6)
sqrt(1/4)          =>  1/2
sqrt(4/9)          =>  2/3
```

### Trig identities

Exact values at all 24 twelfth-multiples of `pi`, plus periodicity and
co-function rules:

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

Sum-to-product, power reduction, double/triple angle are explicit so they
do not silently change the default simplifier:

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

### Log/exp identities

```
log(exp(x))        =>  x
exp(log(x))        =>  x
log(e^x)           =>  x
log(x) + log(y)    =>  log(x*y)
log(x) - log(y)    =>  log(x/y)
3log(x)            =>  log(x^3)
```

### Assignments and functions

```
x = 3
x + 1              =>  = 4

f(x) = x^2 + 1
f(2)               =>  = 5
```

### Numeric evaluation (MPFR)

```
eval(pi)           =>  3.14159265358979
eval(pi, 30)       =>  3.14159265358979323846264338328
eval(pi, 50)       =>  3.1415926535897932384626433832795028841971693993751
eval(sqrt(2), 40)  =>  1.41421356237309504880168872420969807857
```

Second argument is decimal digits (default 15, max 1000; default changeable
with `--precision`). Complex values supported.

### Sum, product, limits, series

```
sum(k, k, 1, 10)           =>  55
sum(k^2, k, 1, 10)         =>  385
sum(k^3, k, 1, 100)        =>  25502500     polynomial closed form
sum(2^k, k, 0, 10)         =>  2047         geometric closed form
sum((k+1)^2, k, 0, 10)     =>  506          expanded, then closed form
product(k, k, 1, 5)        =>  120
sum(1/k^2, k, 1, 100)      =>  exact fraction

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

### Differentiation

```
diff(x^2, x)               =>  2x
diff(sin(x), x)            =>  cos(x)
diff(log(x), x)            =>  1/x
diff(abs(x), x)            =>  sign(x)
diff(asin(x), x)           =>  1/sqrt(-x^2 + 1)
diff(sin(2x), x)           =>  2cos(2x)
diff(x^x, x)               =>  (log(x) + 1)*x^x
```

Partial: `diff(expr, x, y, z)`. Multi-variable works.

### Implicit and parametric differentiation

```
diff_implicit(F, y, x)     → dy/dx = -(∂F/∂x) / (∂F/∂y)
diff_param(x(t), y(t), t)  → dy/dx = (dy/dt) / (dx/dt)
```

```
diff_implicit(x^2 + y^2, y, x)         =>  -x/y
diff_param(t^2, t^3, t)                =>  (3/2)t
```

### Integration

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

v2.4: repeated poles, improper fractions and trig / hyperbolic substitution:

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

Strategy: `atan` form → trig substitution → partial fractions → direct
rules → u-substitution → integration by parts (LIATE). Partial fractions
use exact high-order derivatives for repeated poles and polynomial long
division for improper fractions; denominators above degree 12 are
rejected rather than hanging.

### Algebra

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
poly_div(x^3 - 1, x - 1, x)  =>  quotient: x^2 + x + 1, remainder: 0
partial_fraction(1, (x-1)(x-2), x)   =>  1/(x - 2) - 1/(x - 1)
```

### Equation solving

```
solve(2x + 3 = 7, x)                    =>  x = 2
solve(x^2 - 5x + 6 = 0, x)              =>  x = 3, x = 2
solve(x^2 + 1 = 0, x)                   =>  x = i, x = -i
solve(x^3 - 6x^2 + 11x - 6 = 0, x)      =>  x = 3, x = 2, x = 1
solve(x^3 - 1 = 0, x)                   =>  x = 1, x = -1/2 ± (√3/2)i
solve(x^3 - 2 = 0, x)                   =>  1.2599..., two complex roots
solve((x-1)^3 = 0, x)                   =>  x = 1, x = 1, x = 1
solve(x^5 - x - 1 = 0, x)               =>  five numeric roots
```

**Strategy:**

- Linear → exact
- Quadratic → exact (complex roots if discriminant < 0)
- Cubic and above → exact rational roots, numeric fallback
  (Durand-Kerner, MPFR high precision)
- Repeated roots listed multiple times

**Systems of linear equations:**

```
solve([x + y = 3, x - y = 1], [x, y])              =>  x = 2, y = 1
solve([x + y + z = 6, x - y = 0, z = 2], [x, y, z])  =>  x = 2, y = 2, z = 2
```

**Nonlinear systems (v2.2):** linearity is detected first; nonlinear cases
go through substitution/elimination. Multiple solutions are listed as
"Solution 1 / Solution 2" and deduplicated.

```
solve([x*y = 6, x + y = 5], [x, y])    =>  Solution 1: x = 3, y = 2
                                            Solution 2: x = 2, y = 3
solve([x^2 = 4, y = x + 1], [x, y])   =>  Solution 1: x = 2, y = 3
                                            Solution 2: x = -2, y = -1
```

Transcendental equations (e.g. `sin(x) = 0`) now report "not a linear
equation" instead of returning a half-answer.

### Eigenvalues

```
eigenvalues([[2, 0], [0, 3]])                =>  λ = 3, λ = 2
eigenvalues([[1, 2], [3, 4]])                =>  λ = (1/2)(√33 + 5), λ = (1/2)(-√33 + 5)
eigenvalues([[0, -1], [1, 0]])               =>  λ = i, λ = -i
eigenvalues([[1, 0], [0, 1]])                =>  λ = 1, λ = 1
eigenvalues([[1, 0, 0], [0, 2, 0], [0, 0, 3]])  =>  λ = 1, λ = 2, λ = 3
```

Exact when possible, numeric fallback otherwise.

### Linear algebra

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

Determinant, RREF, inverse, trace, rank, null space, matrix power:

```
det([[x, 1], [1, x]])                =>  x^2 - 1
rref([[1, 2, 3], [4, 5, 6]])         =>  [[1, 0, -1], [0, 1, 2]]
inverse([[1, 2], [3, 4]])            =>  [[-2, 1], [3/2, -1/2]]
trace([[1, 2], [3, 4]])              =>  5
rank([[1, 2], [2, 4]])               =>  1
nullspace([[1, 2], [2, 4]])          =>  [[-2, 1]]
mat_pow([[1, 2], [3, 4]], 2)         =>  [[7, 10], [15, 22]]
```

Linear systems — vector or matrix right-hand side:

```
solve_linear([[1, 1], [1, -1]], [3, 1])            =>  [2, 1]
solve_linear([[1, 1], [1, -1]], [[3, 1], [1, 3]])  =>  [[2, 2], [1, -1]]
```

### Equivalence check

```
verify(x + 1, 1 + x)             =>  true
verify(sin(x)^2 + cos(x)^2, 1)   =>  true
verify(x + 1, x + 2)             =>  false
```

### LaTeX output

`--latex` mode (or `:latex` in the REPL). Prints LaTeX notation:

```
1/2 + 1/3              =>  \frac{5}{6}
(x+1)^2                =>  \left(x + 1\right)^{2}
sin(x)                 =>  \sin\left(x\right)
sqrt(x)                =>  \sqrt{x}
[[1,2],[3,4]]          =>  \begin{pmatrix}1 & 2 \\ 3 & 4\end{pmatrix}
alpha + beta           =>  \alpha + \beta
lambda                 =>  \lambda
```

Greek-letter variable names (`alpha`, `beta`, `gamma`, ..., `omega`) are
automatically converted to LaTeX commands.

`solve` and `eigenvalues` in LaTeX mode deduplicate repeated roots:

```
solve((x-1)^3 = 0, x)
=>  x = 1 \quad (m = 3)
```

---

## Syntax

Precedence, low to high:

```
=              assignment / equation
+ -            add, subtract
* /            multiply, divide (implicit multiplication included)
^              power (right-associative)
-              unary minus
```

- `^` right-associative: `2^3^2 = 512`
- `1/2`, `x/y` for division
- `x^-2` prints as `1/x^2`
- `f(x, y)` for multi-arg functions
- `2x`, `2(x+1)`, `2sin(x)` — implicit multiplication
- `[1, 2, 3]` vectors, `[[1, 2], [3, 4]]` matrices
- `#` to end of line = comment

---

## Errors

Parser points at exact line/column:

```
line 1, col 5: 期望数字、标识符、'[' 或 '('
```

Diagnostic messages are emitted in Chinese. Semantic errors (excerpt):

- `未定义的函数 'f'` (undefined function) — an undefined **symbol**
  is kept as a symbol, not an error
- `除以 0` (division by zero)
- `asin 的定义域是 [-1, 1]` / `log 的定义域是正数` (domain errors)
- `化简步数超限（超过 1000000 步）` (simplify step limit)
- `积分递归深度超限` (integrate recursion depth)
- `不支持的积分形式` (unsupported integral form)
- `矩阵不可逆` (singular matrix)
- `方程组有无穷多解（恒等式）` (identity / infinitely many solutions)
- `方程组无解（矛盾式）` (contradiction / no solution)
- `不是线性方程（系数里仍含 'x'）` (not a linear equation)
- `非线性方程组无解，或超出代入消元的求解能力` (nonlinear system: no
  solution or beyond capability)
- `指数过大` / `迭代次数过多` / `阶数必须是 0..64 的整数` (guard errors)

**Explicit resource caps** (an error, never a crash or a hang):

| Item | Cap |
|---|---|
| Input line length | 65536 chars |
| `sum` / `product` iterations | 100000 |
| `series` order | 64 |
| `identity` size | 256 |
| `eval` precision | 100000 digits |
| User-function recursion | 64 levels |
| Integer exponent | ±1000000 |

**No more "integer overflow" errors** — rationals are GMP-backed.

In the REPL, an error prints and the prompt comes back.

---

## Troubleshooting

**`fatal error: 'mpfr.h' file not found`** — install MPFR and GMP:
`pkg install libmpfr libgmp`

**`undefined reference to 'mpq_xxx'`** — missing `-lgmp`. Already in LDLIBS.

**`missing separator`** — Makefile commands must start with a Tab.

**Segfault** — build with sanitizers and reproduce:

```bash
make debug
./ara_debug
```

ASan points at the exact line.

---

## Project layout

```
ara-mathsky/
├── build.sh                one-step build / run
├── Makefile
├── LICENSE                  AGPL-3.0-only license text
├── README.md
├── README_zh_CN.md
├── CHANGELOG.md
├── CHANGELOG_zh_CN.md
├── .gitignore
├── .github/
│   └── workflows/ci.yml     gcc + clang CI
├── tests/
│   └── run_tests.sh         regression tests
└── src/
    ├── node.{h,c}           expression tree
    ├── number.{h,c}         rationals (GMP mpq_t)
    ├── lexer.{h,c}          tokenizer
    ├── parser.{h,c}         recursive descent
    ├── simplify.{h,c}       simplifier framework
    ├── rules.{h,c}          function simplification rules
    ├── order.{h,c}          expression ordering
    ├── print.{h,c}          tree to math notation (normal / LaTeX)
    ├── env.{h,c}            variable environment
    ├── function.{h,c}       user function table
    ├── diff.{h,c}           differentiation
    ├── integrate.{h,c}      integration
    ├── implicit.{h,c}       implicit differentiation
    ├── param.{h,c}          parametric differentiation
    ├── expand.{h,c}         polynomial expansion
    ├── factor.{h,c}         factoring
    ├── poly.{h,c}           polynomial division and GCD
    ├── partial.{h,c}        partial fraction decomposition
    ├── series.{h,c}         Taylor series
    ├── solve.{h,c}          equation solving + eigenvalues
    ├── det.{h,c}            determinant
    ├── rref.{h,c}           reduced row echelon form
    ├── linear.{h,c}         linear systems, inverse, rank, null space
    ├── error.{h,c}          error handling (longjmp)
    ├── cleanup.{h,c}        per-round resource reclamation
    ├── sum.{h,c}            symbolic summation closed forms
    ├── nonlinear.{h,c}      nonlinear systems
    ├── limit.{h,c}          symbolic limits
    ├── trig.{h,c}           trigexpand / trigreduce
    ├── main.c               entry point
    └── ...
```

### Node types

```
N_INT      integer (long long)
N_RAT      rational (GMP mpq_t)
N_REAL     float
N_SYM      symbol
N_CONST    constant (pi, e, i)
N_FUNC     built-in function
N_ADD      addition
N_MUL      multiplication
N_POW      power
N_EQ       assignment / equation
N_CALL     user function call
N_FUNC_DEF user function definition
N_VECTOR   vector
N_MATRIX   matrix
```

---

## Implementation notes

**Numbers.** Rationals are GMP `mpq_t`. Huge integer literals are promoted to
`N_RAT` at parse time. MPFR handles high-precision decimal `eval`.

**Complex numbers.** `i` is a constant node. `i^k` rules live in
`simplify_pow` and `simplify_mul`. `factor` splits `x^2 + a^2` into
`(x - ai)(x + ai)` when `a` is a perfect square. `eval` handles complex values
with a real/imag pair of `mpfr_t`.

**Series.** Taylor expansion at arbitrary point: repeatedly differentiate,
substitute, divide by n!, multiply by `(x - a)^n`, accumulate.

**Factor.** Difference of squares, perfect squares, quadratic trinomials
(discriminant ≥ 0 and perfect square), then rational roots for cubic and
higher. Also splits quadratics with negative discriminant when `sqrt(-D)` is
rational, giving complex roots.

**Integrate.** Order: `atan` form → partial fractions → direct rules →
u-substitution → integration by parts (LIATE). `atan` form handles
`1/(a x² + b x + c)` with negative discriminant via completing the square.

**Solve.** Linear, quadratic (exact with complex roots), cubic and above
(exact for rational roots; numeric Durand-Kerner for the rest), systems of
linear equations. Repeated roots listed with multiplicity.

**Eigenvalues.** Computes `det(A - λI)`, then solves the resulting polynomial
equation. Reuses `det` and `solve`.

**Print modes.** Normal math notation or LaTeX. Runtime switchable via
`--latex`, `:latex` / `:normal`.

**Memory.** Nodes are `malloc`'d; `node_free` is recursive; `simplify`
consumes the old tree and returns a new one. Errors use `longjmp`. Rationals
are GMP-managed. Verified clean under ASan / UBSan / LeakSanitizer.

---

## Roadmap

```
v0.1 – v0.8   foundations                ✅
v1.0          math core                  ✅
v1.0.1        stability fixes            ✅
v1.0.2        error recovery, guards     ✅
v1.1          calculus extensions        ✅
v1.2          high-precision (MPFR)      ✅
v1.3          algebra                    ✅
v1.3.1        stability fixes            ✅
v1.4          linear algebra             ✅
v1.5          GMP rationals, complex,
              sum/product/limit          ✅
v1.6          big ints, series, factor
              rational roots, integrate
              partial fractions,
              complex eval               ✅
v2.0          equation solving           ✅
v2.1          LaTeX mode, cli options,
              eigenvalues, integrate
              atan form, factor complex,
              sqrt rational              ✅
v2.2          nonlinear systems, symbolic
              summation, error-path cleanup,
              boundary hardening         ✅
v2.3          symbolic limits, trig identities
              (all 12th multiples of pi,
              sum-to-product, power reduction),
              polynomial-power fix,
              LICENSE + CI                 ✅
v2.4          repeated-pole partial fractions,
              improper fractions, trig /
              hyperbolic substitution,
              negative-denominator rational fix,
              integration complexity caps   ✅
1.0.0         SemVer starts here; simplify
              wired into dispatch table;
              limit 1^inf NULL-deref fix
              ((1+1/x)^x -> e)            ✅
```

---

## Changelog

See [CHANGELOG.md](CHANGELOG.md).

---

## The Ara Sky trilogy

Once AMS matures, physics and chemistry follow. Same `Ara-` prefix,
same `-Sky` suffix.

### Ara-PhysicSky (APS)

Physics language on top of AMS. Adds units, dimensional analysis, vectors,
physical constants, physics-specific functions.

### Ara-ChemistrySky (ACS)

Chemistry language on top of the first two. Adds periodic table, molecular
formula parsing, chemical equation balancing, mole calculations, equilibrium
and thermodynamics.

Each layer builds on the one below.

---

## Known limits

- **Integers** in the tree are `long long`, but literals above `LLONG_MAX`
  are promoted to `N_RAT` at parse time.
- Complex numbers are symbolic only (except in `eval`).
- **Limits** are symbolic first: exact substitution, L'Hôpital for 0/0,
  and degree comparison at ±inf. Non-rational expressions (sin, log, …)
  fall back to numeric approximation, explicitly labelled "（数值近似）";
  two-sided sign-changing divergence is reported as undecidable.
- Trig identities: exact special angles and periodicity run in the default
  simplifier; sum-to-product, power reduction and multiple angles are
  available via `trigexpand` / `trigreduce`.
- `factor`: rational roots for cubics and above, complex roots for quadratics
  with rational `sqrt(-D)`. No higher-order complex factorization.
- `integrate`: `atan` form, trig / hyperbolic substitution for
  `sqrt(quadratic)`, and partial fractions with repeated poles (up to
  multiplicity 8) and improper fractions are covered. Denominators above
  degree 12, non-polynomial numerators in improper fractions, and
  irreducible high-degree denominators are explicitly rejected rather
  than guessed.
- Nonlinear systems use substitution/elimination, not a full Gröbner
  basis: transcendental or general high-degree systems report
  "no solution or beyond capability" instead of a plausible wrong answer.
- Symbolic summation covers polynomials and geometric series; other
  forms fall back to iteration (cap 100000 terms).
- `eval` precision, `series` order, `identity` size, `sum` iterations,
  input length and user-function recursion all have explicit caps.
- High-degree equations fall back to Durand-Kerner; repeated roots may
  show a tiny imaginary part from numerical iteration.
- Integration has explicit complexity caps (recursion depth, expression
  size, denominator degree) so pathological inputs fail fast with an
  error instead of hanging.

---

## License

**GNU AGPL-3.0-only** (GNU Affero General Public License v3.0, only version 3)

Licensed under the GNU AGPL v3, *not* "or later" (SPDX: `AGPL-3.0-only`).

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

Key points (not legal advice; the LICENSE text governs):

- Free to use, modify and redistribute, including for commercial purposes;
- **Network interaction counts as conveying**: if you run a modified build
  as a service others can reach over a network, you must offer them the
  Corresponding Source (AGPL section 13 - the key difference from the GPL);
- Modified versions must be marked as changed and stay under AGPL-3.0;
- Keep the copyright notice and full license text; no warranty.

The whole Ara Sky trilogy (Ara-MathSky, Ara-PhysicSky, Ara-ChemistrySky)
uses this same license. The earlier AOL-1.0 is deprecated and replaced by
AGPL-3.0-only.

---

## Contact

- Project: Ara-MathSky
- Author: Laevatain
- Series: Ara Sky (AMS / APS / ACS)