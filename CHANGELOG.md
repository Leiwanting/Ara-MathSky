## [1.0.1] - 2027-01-02 — codename 衡

Internal cleanup release. No user-facing behavior change.

- Remove dead variable `consts` in `tends_to_zero` (set-but-not-used).
- Remove unused static functions `tends_to_zero` / `tends_to_inf` (superseded during 1^infinity refactor).
- Makefile: fix missing space before `-o` in compile rules.
- tests/run_tests.sh: guard `--version` capture under `set -u`; version assertion now matches 1.0.x.

# Changelog

All notable changes to Ara-MathSky are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to a version scheme of `vMAJOR.MINOR[.PATCH]`
with optional codenames.

---


## v2.5 (codename 衡)

Codename policy: a codename now changes only on a MAJOR bump (x.0.0).
The v2.4 line is folded back into 衡, so every 2.x.y release shares it.

### Changed
- `solve` numeric fallback now reconstructs simple rationals. Roots such as
  `1/3` print as `1/3` instead of `0.3333333333`.
- Spurious imaginary parts on multiple roots are gone: a root whose
  imaginary part is below tolerance now prints as a bare real number.

### Fixed
- `node_from_mpfr_rational` initially called a non-existent `node_div`;
  the tree API has no such function. Now uses `node_rat_si`.
- Unused variable and implicit-declaration warnings in solve.c cleaned up.
## [1.0.0] - 2027-01-01 — codename 衡

First SemVer stable release. The version is reset from `v2.5` to `1.0.0`;
from here on it strictly follows [SemVer 2.0.0](https://semver.org/).
Codename policy is unchanged: a codename changes only on a MAJOR bump,
so the 1.x.y line keeps 衡.


- **License change**: replaced the custom AOL-1.0 with **GNU AGPL-3.0-only**
  (SPDX `AGPL-3.0-only`) across the Ara Sky trilogy; AOL-1.0 is deprecated.
  Note section 13: network interaction counts as conveying.

### Added
- `simplify` is wired into the main dispatch table and can be called
  directly. `simplify(sin(pi-x))` → `sin(x)`, `simplify(x+x)` → `2x`.

### Fixed
- `limit` 1^∞ detection: expressions such as `2^x`, `x^x`, `x^(1/x)` that
  were wrongly routed into the 1^∞ path hit a NULL pointer from
  `peel_base_minus_one` that was not checked, then dereferenced it →
  segfault. A NULL check now returns early and defers to the later logic.
  - `(1+1/x)^x` → `e`, `(1+2/x)^x` → `exp(2)`,
    `(1-1/x)^x` → `exp(-1)`, `(1+1/x^2)^x` → `1`.
  - `2^x`, `x^x` and other truly infinite limits now report
    "未能符号判定" instead of crashing.
- Removed dead code after a `return` in `tends_to_inf` (limit.c).

### Known issues
- `tends_to_inf` is defined but not yet called. Wiring it into
  `limit_at_infinity` causes mutual-recursion deadlock; reverted,
  deferred to a later release.

## [Unreleased]

Nothing yet.

---

## [2.4] - 2026-12-09 — codename 溯

### Added

- `integrate` now handles **trig / hyperbolic substitution** for
  `C·sqrt(q)^e` with `e = ±1` and `q` a quadratic in the integration
  variable. One completed-square formula covers all four cases:
  `asin` for `a<0, K2<0` (circle type), `log` for `a>0` (including
  `x^2−1`). Examples:
  `integrate(1/sqrt(1-x^2), x)` → `asin(x)`,
  `integrate(1/sqrt(1+x^2), x)` → `log(sqrt(x^2 + 1) + x)`,
  `integrate(sqrt(4-x^2), x)` → `(1/2)sqrt(-x^2 + 4)*x + 2asin((1/2)x)`,
  `integrate(1/sqrt(x^2+2x+2), x)` → `log(sqrt(x^2 + 2x + 2) + x + 1)`.
- `partial_fraction` and the integrator now support **repeated linear
  poles** up to multiplicity 8, using exact high-order derivatives
  (`A_{i,k} = G_i^{(m_i−k)}(r_i)/(m_i−k)!`) instead of the old residue
  formula that divided by zero at repeated roots.
- **Improper fractions** are handled by polynomial long division first:
  `integrate((x^2+1)/(x-1), x)` → `log((x-1)^2) + (1/2)x^2 + x`.
- Linear factors are normalised to monic form, so `factor` output like
  `(x−1)^2·(−x+1)^2` no longer defeats decomposition.
- Explicit complexity caps for integration: recursion depth 16,
  expression size 1200 nodes, denominator degree 12. Pathological inputs
  such as `integrate(1/(x^100-1), x)` now fail fast with a clear error
  instead of hanging inside `factor`.
- Build & run sections in both READMEs now spell out the GMP/MPFR
  dependencies and the exact compile / start / test commands.
- Regression suite extended from 79/87 to 103/111 checks.

### Fixed

- `mpq_set_si` takes an **unsigned long** denominator. Passing a negative
  `q` (e.g. `node_rat_si(1, -1)`) produced `2^64−1`; this surfaced as
  garbage coefficients like `1/18446744073709551615` in repeated-pole
  integrals. Both `rat_set_si` and `node_rat_si` now move the sign to the
  numerator and use an overflow-safe absolute value.
- The normal-mode printer dropped the numerator `1` when a `−1` coefficient
  was combined with a denominator, printing invalid output `-/x`.
  `-1/x` now prints correctly.
- `try_partial_fractions` built the numerator as `expr·factor(den)`, which
  the simplifier could not always cancel; substituting a pole then hit a
  spurious division by zero. Numerator and denominator are now split
  syntactically, so `integrate(1/(x^2-1), x)` works again.
- A non-monic / high-degree denominator could route into a slow
  integration-by-parts recursion. A cheap syntactic degree hint now
  rejects it before the expensive `factor` call.

### Changed

- Version is now `v2.4` (codename 溯).
- Integration strategy order: `atan` → trig substitution → partial
  fractions → direct rules → u-substitution → parts (LIATE).
- `integrate(1/(2x-1), x)` now returns `(1/2)log(x - 1/2)` (monic form),
  mathematically equivalent to the previous `(1/2)log(2x - 1)` up to a
  constant.

---

## [2.3] - 2026-12-09 — codename 衍

### Added

- Symbolic `limit`: exact substitution, L'Hôpital for 0/0 (up to 4 rounds),
  degree comparison at ±inf, and ±inf detection for even-multiplicity poles.
  Non-rational expressions fall back to numeric approximation, explicitly
  labelled; two-sided sign-changing divergence is reported as undecidable
  instead of a wrong one-sided answer.
  `limit((x^2-1)/(x-1), x, 1)` → `2`, `limit(sin(x)/x, x, 0)` → `1`,
  `limit(2x/(3x+1), x, inf)` → `2/3`.
- Exact trig values for all 24 twelfth-multiples of `pi` (15° included,
  e.g. `sin(pi/12)` → `(√6−√2)/4`), plus periodicity / co-function rules in
  the default simplifier (`sin(pi−x)` → `sin(x)`, `cos(x+pi)` → `−cos(x)`).
- New `trigexpand(expr)`: sum/double/triple-angle expansions, e.g.
  `trigexpand(sin(3x))` → `3sin(x) − 4sin(x)^3`.
- New `trigreduce(expr)`: power reduction and sum-to-product, iterated until
  stable. `trigreduce(sin(x)^4)` → `−½cos(2x) + ⅛cos(4x) + 3/8`;
  half-angle `sin(x/2)^2` → `−½cos(x) + 1/2`.
- `tan` at odd multiples of `pi/2` now raises an explicit domain error.
- `LICENSE` (AOL-1.0), `.gitignore`, and a GitHub Actions CI workflow
  (gcc: build + tests + ASan/UBSan/LSan; clang: build + tests).
- Regression suite extended from 46/54 to 79/87 checks.

### Fixed

- `poly_from_expr` treated `(x+1)^2` — any polynomial base raised to a
  non-negative integer power — as a constant term, so
  `gcd((x+1)^2, x+1, x)` returned `1`. Now does a real polynomial power,
  with a 256-degree guard.
- `solve`'s Durand-Kerner cleanup loop cleared `coeffs[0..deg-1]` but
  `extract_mpfr_coeffs` initialises `coeffs[0..deg]` (off-by-one). The stale
  registration survived the stack frame and `cleanup_round` later called
  `mpfr_clear` on dead stack memory → SEGV. Reproducer:
  `solve((x+1)^4 = 0, x)`. This was latent and got exposed once the
  polynomial-power fix routed the expression through numeric fallback.
- `test-asan` used to set `LD_PRELOAD` to whatever `$(CC) -print-file-name=
  libasan.so` returned, even when that file does not exist (clang / non-GCC
  toolchains). Now preloads only when the file really exists.
- Documentation drift: the `solve((x-1)^3 = 0, x)` example and the
  "repeated roots" wording were verified against actual output.

### Changed

- Version is now `v2.3` (codename 衍).
- `limit` prints an exact expression via `print_expr` instead of
  `printf("%.10g")`.

---

## [2.2] - 2026-12-01 — codename 衡

### Added

- Symbolic summation closed forms (`sum`): exact Faulhaber formulas for
  polynomials (up to degree 24) and geometric series `c·r^k`, computed with
  GMP rationals. Falls back to exact per-term iteration otherwise.
  `sum(k^3, k, 1, 100)` → `25502500` without 100 simplifier passes.
- Nonlinear systems of equations (`solve`): linearity is detected first;
  nonlinear cases use substitution/elimination with root verification,
  back-substitution, canonical variable ordering and solution deduplication.
  Multiple solutions are printed as "Solution 1 / Solution 2".
- Decimal literals are parsed as exact rationals (`1.5 + 2.25` → `15/4`).
- Per-round resource reclamation (`cleanup.{h,c}`): nodes, temporary GMP/MPFR
  values and raw buffers are registered at allocation, detached on persistence,
  and reclaimed on both normal return and `longjmp` error paths.
- Regression suite `tests/run_tests.sh` with `make test` / `make test-asan`.

### Fixed

- `eval` of rational numbers went through `mpq_get_d` first, so digits past
  the 17th were garbage. Now uses `mpfr_set_q` directly.
- `cos²u − sin²u` and `log(x) − log(y)` rules used `mpq_cmp_ui` with a
  negative literal (unsigned), so they never matched. Switched to `mpq_cmp_si`.
- `series` factorial was a `long long` and wrapped at 21!, producing negative
  coefficients. Now a GMP rational.
- `abs` of huge integers was truncated via `mpz_get_si`; `sqrt` used `k*k`
  in loop bounds (overflow) and took `-LLONG_MIN` (UB).
- `2^LLONG_MIN` aborted inside GMP; now reports "exponent too large".
- `identity(n)` cast a `long long` straight to `int` (e.g. 10^12 → 0);
  `eval` digits, `series` order and `--precision` had the same narrowing.
- `sum` / `product`: off-by-one iteration cap, signed subtraction overflow on
  extreme bounds, and a leaked `node_int` per iteration.
- `solve(sin(x)=0, x)` and nonlinear systems silently returned expressions
  still containing the unknowns. Now rejected with an explicit error.
- `simplify_add` insertion sort shallow-copied `TermSort` (which embeds
  `mpq_t`), causing double `mpq_clear`. Fixed with whole-element swaps and
  registry relocation on moves.
- `try_arctan_form` leaked a `Rational`; several error paths leaked nodes,
  token lists and strings. All covered by the reclamation layer.
- User-function recursion had no depth limit; REPL read with a fixed 1024-byte
  buffer (now `getline` with a length cap); illegal characters produced two
  errors and leaked the token list.
- `rref` read possibly uninitialized `rows`/`cols`; the `-i` complex-output
  branch was unreachable.
- REPL variable/function definitions were freed at the end of the round
  (use-after-free on the next input).
- Version string, banner, `--version` and README/Makefile file names were
  inconsistent; `runbg` target renamed to `run-debug`.

### Changed

- Version is now `v2.2` (codename 衡); `CC` defaults to `cc` instead of
  hardcoded `clang`.
- `make test` and `make test-asan` are available; the ASan target automatically
  preloads the runtime for the binary under test only.
- Explicit caps: input 65536 chars, `sum` 100000 iterations, `series` order 64,
  `identity` 256, `eval` 100000 digits, user-function recursion 64, integer
  exponent ±1000000.

---

## [2.1] - 2026-09-27 — codename 珩

### Added

- LaTeX output mode (`print_latex`), switchable at runtime via `--latex`
  and the REPL commands `:latex` / `:normal`.
- Greek-letter symbols are converted to LaTeX commands
  (`alpha` → `\alpha`, `lambda` → `\lambda`, ..., `omega` → `\omega`).
- Command-line options: `--version`, `--help`, `--precision N`.
- `eigenvalues(matrix)` — computes `det(A - λI) = 0`, then solves it.
  Exact when possible, numeric fallback via Durand-Kerner.
- In LaTeX mode, `solve` and `eigenvalues` deduplicate repeated roots
  and print `(m = n)`.
- `integrate`: `1/(a·x² + b·x + c)` with negative discriminant →
  `atan` form via completing the square.
  Example: `integrate(1/(x^2 + 2x + 2), x)` → `atan(x + 1)`.
- `factor`: quadratic with negative discriminant and rational `sqrt(-D)` →
  complex roots.
  Example: `factor(x^2 + 1)` → `(x + i)*(x - i)`.
- `sqrt` of rationals: denominator rationalization.
  Example: `sqrt(1/2)` → `(1/2)sqrt(2)`, `sqrt(2/3)` → `(1/3)sqrt(6)`.

### Changed

- Version string now carries the codename: `Ara-MathSky v2.1 珩`.
- `rat_*` usage inside `integrate.c` updated to the GMP
  write-into-destination API.

### Fixed

- `sqrt` with an `N_RAT` argument was previously left unsimplified.
- Version string, REPL banner, and `--version` output unified.

---

## [2.0] - 2026-09-27 — equation solving

### Added

- `solve(equation, var)` — solves a single equation:
  - linear: exact
  - quadratic: exact, complex roots when discriminant < 0
  - cubic and above: exact rational roots, numeric fallback
    (Durand-Kerner with MPFR high precision)
  - repeated roots listed multiple times (matching multiplicity)
- `solve([eq1, eq2, ...], [x, y, ...])` — systems of linear equations.

### Fixed

- `factor`: `try_diff_squares` paired the coefficients with the wrong base
  (`x^2 - 4` was split as `(x - 1)*(2x - 1)`).
- `solve`: the degree of the polynomial is now extracted from the expanded
  form, so `(x-1)^2(x-2) = 0` works.
- `solve_quadratic_roots`: returns 2 for repeated roots.

---

## [1.6] - 2026-09-26 — big ints, series, factor, integrate, complex eval

### Added

- Big integer literals are promoted to `N_RAT` at parse time.
  `9999999999999999999999999 + 1` now works.
- `series(expr, var, point, order)` — Taylor expansion at an arbitrary point.
- `factor`: rational roots theorem for cubic and higher.
- `integrate`: partial fractions.
- `eval`: complex values.

### Changed

- `rat_to_node` no longer truncates big integers to `long`.
- `Makefile`: `.o`-based incremental compilation, `-MMD -MP` dependency
  tracking, `LDFLAGS` separated, `run` / `runbg` targets.

### Fixed

- `factor_rec`: fixed a double-free in recursive decomposition.
- `factor`: cloned `e` before `factor_rec` (fixes a use-after-free).
- `integrate`: partial-fraction numerator calculation corrected.
- `integrate`: multiple negative-exponent factors in the denominator
  are now handled.

---

## [1.5] - 2026-09-25 — GMP rationals, complex numbers, sum / product / limit

### Added

- `Rational` is now GMP `mpq_t`. Arbitrary precision, no overflow.
- Constant `i` (imaginary unit).
- `i^k` simplification rules: `i^0 = 1`, `i^1 = i`, `i^2 = -1`, `i^3 = -i`.
- `sqrt(-1)` → `i`, `sqrt(-4)` → `2i`.
- `sum(expr, var, low, high)` — exact accumulation.
- `product(expr, var, low, high)` — exact accumulation.
- `limit(expr, var, target)` — numeric approximation, `inf` / `-inf`
  supported.

### Changed

- `rat_*` API changed from "return value" to "write into destination"
  (GMP `mpq_t` is an array type, not copyable by assignment).
- All "integer overflow" errors removed.

### Fixed

- `simplify_mul`: `i^k` contributions are folded into `prod` before the
  coefficient is inserted.
- `rref`: the normalize step no longer leaves a dangling pointer.

---

## [1.4] - 2026-09-24 — linear algebra

### Added

- `det(matrix)` — determinant.
- `rref(matrix)` — reduced row echelon form.
- `solve_linear(A, b)` — solve `A·x = b` (vector `b`) or `A·X = B` (matrix `B`).
- `inverse(matrix)` — matrix inverse.
- `trace(matrix)` — matrix trace.
- `rank(matrix)` — matrix rank.
- `nullspace(matrix)` — basis of the null space.
- `mat_pow(matrix, n)` — integer matrix power (negative exponents invert first).
- `diag(vector)` — build a diagonal matrix.
- Vector / matrix addition, scalar multiplication, matrix multiplication.
- `dot`, `norm`, `cross`.
- `transpose`, `identity`.

### Changed

- `det`: Laplace expansion for `n ≤ 4`, Gaussian elimination `O(n³)` for `n > 4`.
- `node_is_zero` / `node_is_one` promoted to `node.h` / `node.c`.
- `Makefile`: `-Wall -Wextra -Werror` for release;
  ASan + UBSan + LeakSanitizer for `make debug`.

### Fixed

- `rref`: use-after-free when eliminating a column.
- `main.c`: double-free in every `simplify(x); node_free(x);` call site.
- `node_clone`: `N_FUNC_DEF` branch was returning `NULL`.
- `factor`: quadratic trinomial detection dropped the sign of each term.

---

## [1.3.1] - 2026-09-23 — stability fixes

### Fixed

- Symbolic commands no longer substitute global variables.
- Self-referential assignment rejected: `x = x + 1` errors.
- Function definition frees the original body.
- `diff_implicit` clones `F` completely.
- `node_compare_struct` uses `__int128` for `N_RAT` comparison.
- `rat_make` handles `LLONG_MIN`.
- `rat_pow` handles exponent `LLONG_MIN`.
- `node_same` supports `N_FUNC_DEF`.
- `integrate` recursion depth capped at 100.
- `integrate` temp variables are unique per call.

### Changed

- `env.c` uses `node_clone`.

---

## [1.3] - 2026-09-23 — algebra

### Added

- `expand(expr)`.
- `factor(expr)` — difference of squares, perfect squares.
- `gcd(P, Q, x)` — polynomial GCD.
- `poly_div(P, Q, x)` — polynomial division.
- `partial_fraction(P, Q, x)` — partial fraction decomposition.

### Changed

- `verify` now expands before comparing.
- `node_clone` and `node_same` are public APIs.
- `simplify_add` merges like terms via sort + linear scan.
- `print.c` unified: negative-sign handling, fraction parenthesization.

---

## [1.2] - 2026-09-22 — high precision (MPFR)

### Added

- `eval(expr, digits)` — decimal digits, default 15, max 1000.
- Internally MPFR-backed.
- `pi`, `e` computed at high precision.

### Changed

- `eval` no longer restricted to integer exponents.
- `Makefile` links `-lmpfr -lgmp`.

---

## [1.1] - 2026-09-22 — calculus extensions

### Added

- `diff(expr, x, y, z)` — multi-variable partials.
- `diff_implicit(F, y, x)`.
- `diff_param(x(t), y(t), t)`.
- Implicit multiplication: `2x`, `2(x+1)`, `(x+1)(x-1)`, `2sin(x)`, `2pi`.

### Fixed

- Function parameters shadow global variables.
- Flatten `Mul(c, Mul(...))`.

---

## [1.0.2] - 2026-09-21 — error recovery and guards

### Added

- `error_throw` with `longjmp` — the REPL survives errors.
- Simplify step limit (1,000,000).
- Skip blank input.
- Domain checks: `sqrt`, `log`, `asin`, `acos`.
- Fast filter for trig identity detection.
- Empty function parameter list rejected.

### Changed

- All `exit(1)` → `error_throw`.
- `node_clone` promoted to `node.h` / `node.c`.

### Fixed

- Fixed 4 memory leaks (eval, diff, integrate, verify).
- Integer overflow now errors instead of Infinity.
- `realloc` via a temporary variable.

---

## [1.0] - 2026-09-21 — math core

### Added

- Trig, log / exp, abs / sign identities.
- `integrate`.
- `verify`.
- `diff` extensions: `f^g`, `abs`, inverse trig.

---

## [0.8] - 2026-09-20 — ordering + trig identities

## [0.7] - 2026-09-20 — `diff`

## [0.6] - 2026-09-19 — float + `eval`

## [0.5] - 2026-09-19 — elementary functions, constants

## [0.4] - 2026-09-18 — user functions

## [0.3] - 2026-09-18 — variables

## [0.2] - 2026-09-17 — rationals, symbols, simplification

## [0.1] - 2026-09-17 — integers, four operations, power

---

[Unreleased]: https://example.com/compare/v2.4...HEAD
[2.4]: https://example.com/compare/v2.3...v2.4
[2.3]: https://example.com/compare/v2.2...v2.3
[2.2]: https://example.com/compare/v2.1...v2.2
[2.1]: https://example.com/compare/v2.0...v2.1
[2.0]: https://example.com/compare/v1.6...v2.0
[1.6]: https://example.com/compare/v1.5...v1.6
[1.5]: https://example.com/compare/v1.4...v1.5
[1.4]: https://example.com/compare/v1.3.1...v1.4
[1.3.1]: https://example.com/compare/v1.3...v1.3.1
[1.3]: https://example.com/compare/v1.2...v1.3
[1.2]: https://example.com/compare/v1.1...v1.2
[1.1]: https://example.com/compare/v1.0.2...v1.1
[1.0.2]: https://example.com/compare/v1.0...v1.0.2
[1.0]: https://example.com/compare/v0.8...v1.0
[0.8]: https://example.com/compare/v0.7...v0.8
[0.7]: https://example.com/compare/v0.6...v0.7
[0.6]: https://example.com/compare/v0.5...v0.6
[0.5]: https://example.com/compare/v0.4...v0.5
[0.4]: https://example.com/compare/v0.3...v0.4
[0.3]: https://example.com/compare/v0.2...v0.3
[0.2]: https://example.com/compare/v0.1...v0.2
[0.1]: https://example.com/releases/tag/v0.1