/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* solve.c - 方程求解 */
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <mpfr.h>
#include "node.h"
#include "solve.h"
#include "nonlinear.h"
#include "diff.h"
#include "simplify.h"
#include "expand.h"
#include "factor.h"
#include "poly.h"
#include "linear.h"
#include "det.h"
#include "error.h"

#include "cleanup.h"
static Node *subst_var(Node *n, const char *var, Node *val) {
    if (!n) return NULL;
    switch (n->type) {
        case N_SYM:
            if (strcmp(n->name, var) == 0) return node_clone(val);
            return node_sym(n->name);
        case N_INT: return node_int(n->i);
        case N_RAT: return node_rat(n->r);
        case N_REAL: return node_real(n->d);
        case N_CONST: return node_const(n->name);
        case N_FUNC:
            return node_func(n->func.name,
                             subst_var(n->func.arg, var, val));
        case N_ADD:
        case N_MUL:
        case N_VECTOR:
        case N_MATRIX: {
            Node **args = cleanup_alloc(n->list.n * sizeof(Node *));
            for (int i = 0; i < n->list.n; i++)
                args[i] = subst_var(n->list.args[i], var, val);
            Node *r = node_alloc_raw();
            r->type = n->type;
            r->list.args = args;
            r->list.n = n->list.n;
            return r;
        }
        case N_POW:
            return node_pow(subst_var(n->pow.base, var, val),
                            subst_var(n->pow.exp, var, val));
        case N_EQ:
            return node_eq(subst_var(n->eq.lhs, var, val),
                           subst_var(n->eq.rhs, var, val));
        case N_CALL: {
            Node **args = cleanup_alloc(n->call.n * sizeof(Node *));
            for (int i = 0; i < n->call.n; i++)
                args[i] = subst_var(n->call.args[i], var, val);
            return node_call(n->call.fname, args, n->call.n);
        }
        case N_FUNC_DEF:
            return NULL;
    }
    return NULL;
}

static int is_zero_node(Node *n) {
    return (n->type == N_INT && n->i == 0)
        || (n->type == N_RAT && mpq_sgn(n->r) == 0);
}

/* 表达式里是否还含某个变量（用于拒绝把非线性方程当线性解） */
static int expr_has_var(Node *n, const char *var) {
    if (!n) return 0;
    switch (n->type) {
        case N_SYM: return strcmp(n->name, var) == 0;
        case N_INT: case N_RAT: case N_REAL: case N_CONST: return 0;
        case N_FUNC: return expr_has_var(n->func.arg, var);
        case N_ADD: case N_MUL: case N_VECTOR: case N_MATRIX:
            for (int i = 0; i < n->list.n; i++)
                if (expr_has_var(n->list.args[i], var)) return 1;
            return 0;
        case N_POW:
            return expr_has_var(n->pow.base, var)
                || expr_has_var(n->pow.exp, var);
        case N_EQ:
            return expr_has_var(n->eq.lhs, var)
                || expr_has_var(n->eq.rhs, var);
        case N_CALL:
            for (int i = 0; i < n->call.n; i++)
                if (expr_has_var(n->call.args[i], var)) return 1;
            return 0;
        case N_FUNC_DEF: return expr_has_var(n->funcdef.body, var);
    }
    return 0;
}

/* ===== 线性 ===== */

static Node *solve_linear_eq(Node *F, const char *var) {
    Node *a = diff(F, var);
    a = simplify(a);

    Node *zero = node_int(0);
    Node *b = subst_var(F, var, zero);
    node_free(zero);
    b = simplify(b);

    if (expr_has_var(a, var)) {
        node_free(a); node_free(b);
        error_throw("错误：不是线性方程（系数里仍含 '%s'）", var);
    }

    if (is_zero_node(a)) {
        if (is_zero_node(b)) {
            node_free(a); node_free(b);
            error_throw("错误：方程有无穷多解（恒等式）");
        } else {
            node_free(a); node_free(b);
            error_throw("错误：方程无解（矛盾式）");
        }
    }

    Node *neg_b = node_neg(node_clone(b));
    Node *inv_a = node_pow(node_clone(a), node_int(-1));
    Node *result = simplify(node_mul(neg_b, inv_a));

    node_free(a);
    node_free(b);
    return result;
}

/* ===== 二次 ===== */

static int extract_quadratic(Node *F, const char *var,
                              Node **a_out, Node **b_out, Node **c_out) {
    Node *d1 = diff(F, var);
    d1 = simplify(d1);
    Node *d2 = diff(d1, var);
    d2 = simplify(d2);
    node_free(d1);

    Node *zero = node_int(0);
    Node *d2_at_0 = subst_var(d2, var, zero);
    d2_at_0 = simplify(d2_at_0);
    node_free(zero);

    Node *check = simplify(node_add(node_clone(d2),
                                    node_neg(node_clone(d2_at_0))));
    int is_const_d2 = is_zero_node(check);
    node_free(check);

    if (!is_const_d2) {
        node_free(d2); node_free(d2_at_0);
        return 0;
    }

    Node *half = node_rat_si(1, 2);
    Node *a = simplify(node_mul(node_clone(d2_at_0), half));
    node_free(d2); node_free(d2_at_0);

    if (is_zero_node(a)) {
        node_free(a);
        return 0;
    }

    Node *dF = diff(F, var);
    dF = simplify(dF);
    Node *zero2 = node_int(0);
    Node *b = subst_var(dF, var, zero2);
    node_free(zero2);
    b = simplify(b);
    node_free(dF);

    Node *zero3 = node_int(0);
    Node *c = subst_var(F, var, zero3);
    node_free(zero3);
    c = simplify(c);

    *a_out = a; *b_out = b; *c_out = c;
    return 1;
}

static int solve_quadratic_roots(Node *a, Node *b, Node *c,
                                  Node **roots_out) {
    Node *b2 = simplify(node_mul(node_clone(b), node_clone(b)));
    Node *four = node_int(4);
    Node *four_ac = simplify(node_mul(node_mul(four, node_clone(a)),
                                       node_clone(c)));
    Node *d = simplify(node_add(b2, node_neg(four_ac)));

    if (is_zero_node(d)) {
        Node *neg_b = node_neg(node_clone(b));
        Node *two_a = simplify(node_mul(node_int(2), node_clone(a)));
        Node *root = simplify(node_mul(neg_b, node_pow(two_a, node_int(-1))));
        roots_out[0] = node_clone(root);
        roots_out[1] = root;
        node_free(d);
        return 2;
    }

    Node *sqrt_d = node_func("sqrt", node_clone(d));
    sqrt_d = simplify(sqrt_d);

    Node *neg_b = node_neg(node_clone(b));
    Node *two_a = simplify(node_mul(node_int(2), node_clone(a)));

    roots_out[0] = simplify(node_mul(
        node_add(node_clone(neg_b), node_clone(sqrt_d)),
        node_pow(node_clone(two_a), node_int(-1))));
    roots_out[1] = simplify(node_mul(
        node_add(node_clone(neg_b), node_neg(node_clone(sqrt_d))),
        node_pow(node_clone(two_a), node_int(-1))));

    node_free(d); node_free(sqrt_d); node_free(neg_b); node_free(two_a);
    return 2;
}

/* ===== 数值求根（Durand-Kerner） ===== */

#define DK_MAX_ITER 200
#define DK_PREC 256
#define MAX_DEG 64

static int extract_mpfr_coeffs(Node *F, const char *var,
                                mpfr_t *coeffs, int max_deg) {
    Poly *P = poly_from_expr(F, var);
    if (!P) return -1;

    int deg = P->degree;
    if (deg > max_deg) { poly_free(P); return -1; }

    for (int i = 0; i <= deg; i++) {
        Node *c = P->coeffs[i];
        if (c->type == N_INT) {
            MPFR_INIT2(coeffs[i], DK_PREC);
            mpfr_set_si(coeffs[i], c->i, MPFR_RNDN);
        } else if (c->type == N_RAT) {
            MPFR_INIT2(coeffs[i], DK_PREC);
            /* 直接用 mpfr_set_q，避免 mpz_get_si 把大分子/分母截断 */
            mpfr_set_q(coeffs[i], c->r, MPFR_RNDN);
        } else {
            for (int j = 0; j < i; j++) MPFR_CLEAR(coeffs[j]);
            poly_free(P);
            return -1;
        }
    }

    poly_free(P);
    return deg;
}

static void poly_eval_c(mpfr_t *coeffs, int deg,
                        mpfr_t zr, mpfr_t zi,
                        mpfr_t out_r, mpfr_t out_i) {
    mpfr_t pr, pi, tr, ti, tmp;
    MPFR_INIT2(pr, DK_PREC);
    MPFR_INIT2(pi, DK_PREC);
    MPFR_INIT2(tr, DK_PREC);
    MPFR_INIT2(ti, DK_PREC);
    MPFR_INIT2(tmp, DK_PREC);

    mpfr_set(pr, coeffs[deg], MPFR_RNDN);
    mpfr_set_zero(pi, 1);
    for (int i = deg - 1; i >= 0; i--) {
        mpfr_mul(tr, pr, zr, MPFR_RNDN);
        mpfr_mul(tmp, pi, zi, MPFR_RNDN);
        mpfr_sub(tr, tr, tmp, MPFR_RNDN);
        mpfr_mul(ti, pr, zi, MPFR_RNDN);
        mpfr_mul(tmp, pi, zr, MPFR_RNDN);
        mpfr_add(ti, ti, tmp, MPFR_RNDN);
        mpfr_add(pr, tr, coeffs[i], MPFR_RNDN);
        mpfr_set(pi, ti, MPFR_RNDN);
    }
    mpfr_set(out_r, pr, MPFR_RNDN);
    mpfr_set(out_i, pi, MPFR_RNDN);

    MPFR_CLEAR(pr); MPFR_CLEAR(pi);
    MPFR_CLEAR(tr); MPFR_CLEAR(ti);
    MPFR_CLEAR(tmp);
}

Node *node_from_mpfr_rational(mpfr_t v);

static void durand_kerner(mpfr_t *coeffs, int deg,
                          mpfr_t *roots_r, mpfr_t *roots_i) {
    mpfr_t base_r, base_i;
    MPFR_INIT2(base_r, DK_PREC);
    MPFR_INIT2(base_i, DK_PREC);
    mpfr_set_d(base_r, 0.4, MPFR_RNDN);
    mpfr_set_d(base_i, 0.9, MPFR_RNDN);

    for (int i = 0; i < deg; i++) {
        mpfr_set_ui(roots_r[i], 1, MPFR_RNDN);
        mpfr_set_zero(roots_i[i], 1);
        for (int k = 0; k < i; k++) {
            mpfr_t nr, ni, t;
            MPFR_INIT2(nr, DK_PREC);
            MPFR_INIT2(ni, DK_PREC);
            MPFR_INIT2(t, DK_PREC);
            mpfr_mul(nr, roots_r[i], base_r, MPFR_RNDN);
            mpfr_mul(t, roots_i[i], base_i, MPFR_RNDN);
            mpfr_sub(nr, nr, t, MPFR_RNDN);
            mpfr_mul(ni, roots_r[i], base_i, MPFR_RNDN);
            mpfr_mul(t, roots_i[i], base_r, MPFR_RNDN);
            mpfr_add(ni, ni, t, MPFR_RNDN);
            mpfr_set(roots_r[i], nr, MPFR_RNDN);
            mpfr_set(roots_i[i], ni, MPFR_RNDN);
            MPFR_CLEAR(nr); MPFR_CLEAR(ni); MPFR_CLEAR(t);
        }
    }
    MPFR_CLEAR(base_r); MPFR_CLEAR(base_i);

    mpfr_t Pzr, Pzi, denom_r, denom_i;
    mpfr_t dr, di, dd, t2;
    MPFR_INIT2(Pzr, DK_PREC);
    MPFR_INIT2(Pzi, DK_PREC);
    MPFR_INIT2(denom_r, DK_PREC);
    MPFR_INIT2(denom_i, DK_PREC);
    MPFR_INIT2(dr, DK_PREC);
    MPFR_INIT2(di, DK_PREC);
    MPFR_INIT2(dd, DK_PREC);
    MPFR_INIT2(t2, DK_PREC);

    mpfr_t thresh;
    MPFR_INIT2(thresh, DK_PREC);
    mpfr_set_ui(thresh, 1, MPFR_RNDN);
    mpfr_div_2ui(thresh, thresh, 40, MPFR_RNDN);

    for (int iter = 0; iter < DK_MAX_ITER; iter++) {
        int all_small = 1;
        for (int i = 0; i < deg; i++) {
            poly_eval_c(coeffs, deg, roots_r[i], roots_i[i], Pzr, Pzi);

            mpfr_set_ui(denom_r, 1, MPFR_RNDN);
            mpfr_set_zero(denom_i, 1);
            for (int j = 0; j < deg; j++) {
                if (j == i) continue;
                mpfr_t sjr, sji, nr, ni;
                MPFR_INIT2(sjr, DK_PREC);
                MPFR_INIT2(sji, DK_PREC);
                MPFR_INIT2(nr, DK_PREC);
                MPFR_INIT2(ni, DK_PREC);
                mpfr_sub(sjr, roots_r[i], roots_r[j], MPFR_RNDN);
                mpfr_sub(sji, roots_i[i], roots_i[j], MPFR_RNDN);
                mpfr_mul(nr, denom_r, sjr, MPFR_RNDN);
                mpfr_mul(t2, denom_i, sji, MPFR_RNDN);
                mpfr_sub(nr, nr, t2, MPFR_RNDN);
                mpfr_mul(ni, denom_r, sji, MPFR_RNDN);
                mpfr_mul(t2, denom_i, sjr, MPFR_RNDN);
                mpfr_add(ni, ni, t2, MPFR_RNDN);
                mpfr_set(denom_r, nr, MPFR_RNDN);
                mpfr_set(denom_i, ni, MPFR_RNDN);
                MPFR_CLEAR(sjr); MPFR_CLEAR(sji);
                MPFR_CLEAR(nr); MPFR_CLEAR(ni);
            }

            mpfr_mul(dd, denom_r, denom_r, MPFR_RNDN);
            mpfr_mul(t2, denom_i, denom_i, MPFR_RNDN);
            mpfr_add(dd, dd, t2, MPFR_RNDN);

            mpfr_mul(dr, Pzr, denom_r, MPFR_RNDN);
            mpfr_mul(t2, Pzi, denom_i, MPFR_RNDN);
            mpfr_add(dr, dr, t2, MPFR_RNDN);
            mpfr_div(dr, dr, dd, MPFR_RNDN);

            mpfr_mul(di, Pzi, denom_r, MPFR_RNDN);
            mpfr_mul(t2, Pzr, denom_i, MPFR_RNDN);
            mpfr_sub(di, di, t2, MPFR_RNDN);
            mpfr_div(di, di, dd, MPFR_RNDN);

            mpfr_sub(roots_r[i], roots_r[i], dr, MPFR_RNDN);
            mpfr_sub(roots_i[i], roots_i[i], di, MPFR_RNDN);

            mpfr_t abs_dr;
            MPFR_INIT2(abs_dr, DK_PREC);
            mpfr_abs(abs_dr, dr, MPFR_RNDN);
            if (mpfr_cmp(abs_dr, thresh) > 0) all_small = 0;
            MPFR_CLEAR(abs_dr);
        }
        if (all_small) break;
    }

    MPFR_CLEAR(Pzr); MPFR_CLEAR(Pzi);
    MPFR_CLEAR(denom_r); MPFR_CLEAR(denom_i);
    MPFR_CLEAR(dr); MPFR_CLEAR(di);
    MPFR_CLEAR(dd); MPFR_CLEAR(t2);
    MPFR_CLEAR(thresh);
}

/* ===== 主求解 ===== */

static Node *solve_poly(Node *F, const char *var) {
    Node *a = NULL, *b = NULL, *c = NULL;
    if (extract_quadratic(F, var, &a, &b, &c)) {
        Node *roots[2];
        int n = solve_quadratic_roots(a, b, c, roots);
        node_free(a); node_free(b); node_free(c);

        Node **sol = cleanup_alloc(n * sizeof(Node *));
        for (int i = 0; i < n; i++)
            sol[i] = node_eq(node_sym(var), roots[i]);
        return node_vector(sol, n);
    }

    Node *lin = solve_linear_eq(F, var);
    Node **sol1 = cleanup_alloc(sizeof(Node *));
    sol1[0] = node_eq(node_sym(var), lin);
    return node_vector(sol1, 1);
}

static Node *solve_high_degree(Node *F, const char *var) {
    Node *Ff = factor(node_clone(F));
    Ff = simplify(Ff);

    Node **roots = NULL;
    int nroots = 0, cap = 0;

    #define PUSH_ROOT(r) do { \
        if (nroots == cap) { cap = cap ? cap * 2 : 8; \
            roots = xrealloc(roots, cap * sizeof(Node *)); } \
        roots[nroots++] = (r); \
    } while (0)

    Node **factors;
    int nf;
    int need_free = 0;
    if (Ff->type == N_MUL) {
        nf = Ff->list.n;
        factors = Ff->list.args;
    } else {
        nf = 1;
        factors = cleanup_alloc(sizeof(Node *));
        factors[0] = Ff;
        need_free = 1;
    }

    for (int i = 0; i < nf; i++) {
        Node *fac = factors[i];
        Node *fac_e = expand(node_clone(fac));
        fac_e = simplify(fac_e);

        Poly *P = poly_from_expr(fac_e, var);
        int deg = P->degree;
        poly_free(P);

        if (deg == 1) {
            Node *r = solve_linear_eq(fac_e, var);
            PUSH_ROOT(r);
            node_free(fac_e);
        } else if (deg == 2) {
            Node *a, *b, *c;
            if (extract_quadratic(fac_e, var, &a, &b, &c)) {
                Node *qr[2];
                int nq = solve_quadratic_roots(a, b, c, qr);
                node_free(a); node_free(b); node_free(c);
                for (int k = 0; k < nq; k++) PUSH_ROOT(qr[k]);
            }
            node_free(fac_e);
        } else {
            if (deg > MAX_DEG) {
                node_free(fac_e);
                continue;
            }
            mpfr_t coeffs[MAX_DEG + 1];
            int d = extract_mpfr_coeffs(fac_e, var, coeffs, MAX_DEG);
            node_free(fac_e);
            if (d < 0) continue;

            mpfr_t rr[MAX_DEG], ri[MAX_DEG];
            for (int k = 0; k < d; k++) {
                MPFR_INIT2(rr[k], DK_PREC);
                MPFR_INIT2(ri[k], DK_PREC);
            }
            durand_kerner(coeffs, d, rr, ri);

            for (int k = 0; k < d; k++) {
                Node *root;
                mpfr_t abs_im, abs_re, thresh, scaled;
                MPFR_INIT2(abs_im, DK_PREC);
                MPFR_INIT2(abs_re, DK_PREC);
                MPFR_INIT2(thresh, DK_PREC);
                MPFR_INIT2(scaled, DK_PREC);
                mpfr_abs(abs_im, ri[k], MPFR_RNDN);
                mpfr_abs(abs_re, rr[k], MPFR_RNDN);
                mpfr_set_d(thresh, 1e-20, MPFR_RNDN);
                mpfr_mul_d(scaled, abs_re, 1e-20, MPFR_RNDN);
                if (mpfr_cmp(scaled, thresh) > 0)
                    mpfr_set(thresh, scaled, MPFR_RNDN);
                int treat_as_real = (mpfr_cmp(abs_im, thresh) < 0);
                MPFR_CLEAR(abs_im); MPFR_CLEAR(abs_re);
                MPFR_CLEAR(thresh); MPFR_CLEAR(scaled);

                if (treat_as_real) {
                    /* v2.5：先试还原成简单有理数，避免 1/3 打成 0.3333333333 */
                    Node *rat = node_from_mpfr_rational(rr[k]);
                    if (rat) root = rat;
                    else root = node_real(mpfr_get_d(rr[k], MPFR_RNDN));
                } else {
                    Node *re_n = node_from_mpfr_rational(rr[k]);
                    Node *im_n = node_from_mpfr_rational(ri[k]);
                    if (!re_n) re_n = node_real(mpfr_get_d(rr[k], MPFR_RNDN));
                    if (!im_n) im_n = node_real(mpfr_get_d(ri[k], MPFR_RNDN));
                    if (node_is_zero(im_n)) { root = re_n; }
                    else {
                        Node *im_i = node_mul(im_n, node_const("i"));
                        root = node_add(re_n, im_i);
                    }
                }
                PUSH_ROOT(root);
            }

            /* v2.3 修复：extract_mpfr_coeffs 初始化了 coeffs[0..d]（共 d+1 个，
               最高次项供 poly_eval_c 使用），但以前这里只清到 d-1。
               漏掉的 coeffs[d] 留在清理登记表里，栈帧销毁后 cleanup_round
               再 mpfr_clear 一块失效栈内存 → SEGV。 */
            for (int k = 0; k <= d; k++) MPFR_CLEAR(coeffs[k]);
            for (int k = 0; k < d; k++) {
                MPFR_CLEAR(rr[k]);
                MPFR_CLEAR(ri[k]);
            }
        }
    }

    if (need_free) cleanup_free(factors);
    node_free(Ff);

    Node **sol = cleanup_alloc(nroots * sizeof(Node *));
    for (int i = 0; i < nroots; i++)
        sol[i] = node_eq(node_sym(var), roots[i]);
    cleanup_free(roots);
    return node_vector(sol, nroots);

    #undef PUSH_ROOT
}

Node *solve(Node *eq, const char *var) {
    if (!eq || eq->type != N_EQ)
        error_throw("错误：solve 需要方程（=）");

    Node *F = node_add(node_clone(eq->eq.lhs),
                       node_neg(node_clone(eq->eq.rhs)));
    F = simplify(F);

    Node *Fe = expand(node_clone(F));
    Poly *P = poly_from_expr(Fe, var);
    int deg = P->degree;
    poly_free(P);
    node_free(Fe);

    Node *result;
    if (deg <= 2) {
        result = solve_poly(F, var);
    } else {
        result = solve_high_degree(F, var);
    }

    node_free(F);
    return result;
}

/* ===== 方程组 ===== */

Node *solve_system(Node *eqs, Node *vars) {
    if (!eqs || eqs->type != N_VECTOR)
        error_throw("错误：solve 的方程组必须是 [eq1, eq2, ...]");
    if (!vars || vars->type != N_VECTOR)
        error_throw("错误：solve 的变量列表必须是 [x, y, ...]");

    int neq = eqs->list.n;
    int nvar = vars->list.n;
    if (neq != nvar)
        error_throw("错误：方程数（%d）与变量数（%d）不匹配", neq, nvar);

    for (int i = 0; i < neq; i++) {
        if (eqs->list.args[i]->type != N_EQ)
            error_throw("错误：方程组里必须都是方程（=）");
    }
    for (int j = 0; j < nvar; j++) {
        if (vars->list.args[j]->type != N_SYM)
            error_throw("错误：变量列表里必须都是符号");
    }

    /* v2.2：先判线性。v2.1 会把 diff 里残留的符号当成系数塞进
     * solve_linear，对非线性方程组输出「含 x、y 自身」的垃圾且不报错。 */
    for (int i = 0; i < neq; i++) {
        Node *eq = eqs->list.args[i];
        Node *F = node_add(node_clone(eq->eq.lhs),
                           node_neg(node_clone(eq->eq.rhs)));
        for (int j = 0; j < nvar; j++) {
            Node *d = diff(F, vars->list.args[j]->name);
            d = simplify(d);
            for (int k = 0; k < nvar; k++) {
                if (expr_has_var(d, vars->list.args[k]->name)) {
                    node_free(d); node_free(F);
                    return solve_system_nonlinear(eqs, vars);
                }
            }
            node_free(d);
        }
        node_free(F);
    }

    Node **Fs = cleanup_alloc(neq * sizeof(Node *));
    for (int i = 0; i < neq; i++) {
        Node *eq = eqs->list.args[i];
        Node *F = node_add(node_clone(eq->eq.lhs),
                           node_neg(node_clone(eq->eq.rhs)));
        Fs[i] = simplify(F);
    }

    Node **A_rows = cleanup_alloc(neq * sizeof(Node *));
    for (int i = 0; i < neq; i++) {
        Node **elems = cleanup_alloc(nvar * sizeof(Node *));
        for (int j = 0; j < nvar; j++) {
            const char *vj = vars->list.args[j]->name;
            Node *coef = diff(Fs[i], vj);
            coef = simplify(coef);
            elems[j] = coef;
        }
        A_rows[i] = node_vector(elems, nvar);
    }
    Node *A = node_matrix(A_rows, neq);

    Node **b_elems = cleanup_alloc(neq * sizeof(Node *));
    for (int i = 0; i < neq; i++) {
        Node *F0 = node_clone(Fs[i]);
        for (int j = 0; j < nvar; j++) {
            const char *vj = vars->list.args[j]->name;
            Node *zero = node_int(0);
            Node *tmp = subst_var(F0, vj, zero);
            node_free(zero);
            node_free(F0);
            F0 = tmp;
        }
        F0 = simplify(F0);
        b_elems[i] = simplify(node_neg(F0));
    }
    Node *b = node_vector(b_elems, neq);

    Node *sol_vec = solve_linear(A, b);

    Node **sol = cleanup_alloc(nvar * sizeof(Node *));
    for (int j = 0; j < nvar; j++) {
        Node *v = node_sym(vars->list.args[j]->name);
        Node *val = simplify(node_clone(sol_vec->list.args[j]));
        sol[j] = node_eq(v, val);
    }

    for (int i = 0; i < neq; i++) node_free(Fs[i]);
    cleanup_free(Fs);
    node_free(A);
    node_free(b);
    node_free(sol_vec);

    return node_vector(sol, nvar);
}

/* ===== 特征值 ===== */

/*
 * 把 N_EQ 树里的 __lambda__ 符号替换成 lambda 符号（新树）
 */
static Node *rename_lambda(Node *n) {
    if (!n) return NULL;
    switch (n->type) {
        case N_SYM:
            if (strcmp(n->name, "__lambda__") == 0)
                return node_sym("lambda");
            return node_sym(n->name);
        case N_INT: return node_int(n->i);
        case N_RAT: return node_rat(n->r);
        case N_REAL: return node_real(n->d);
        case N_CONST: return node_const(n->name);
        case N_FUNC:
            return node_func(n->func.name, rename_lambda(n->func.arg));
        case N_ADD:
        case N_MUL:
        case N_VECTOR:
        case N_MATRIX: {
            Node **args = cleanup_alloc(n->list.n * sizeof(Node *));
            for (int i = 0; i < n->list.n; i++)
                args[i] = rename_lambda(n->list.args[i]);
            Node *r = node_alloc_raw();
            r->type = n->type;
            r->list.args = args;
            r->list.n = n->list.n;
            return r;
        }
        case N_POW:
            return node_pow(rename_lambda(n->pow.base),
                            rename_lambda(n->pow.exp));
        case N_EQ:
            return node_eq(rename_lambda(n->eq.lhs),
                           rename_lambda(n->eq.rhs));
        case N_CALL: {
            Node **args = cleanup_alloc(n->call.n * sizeof(Node *));
            for (int i = 0; i < n->call.n; i++)
                args[i] = rename_lambda(n->call.args[i]);
            return node_call(n->call.fname, args, n->call.n);
        }
        case N_FUNC_DEF:
            return NULL;
    }
    return NULL;
}

Node *eigenvalues(Node *A) {
    if (!A || A->type != N_MATRIX)
        error_throw("错误：eigenvalues 需要一个方阵");

    int n = A->list.n;
    if (n == 0)
        error_throw("错误：eigenvalues 需要一个方阵");
    for (int i = 0; i < n; i++) {
        if (A->list.args[i]->type != N_VECTOR
            || A->list.args[i]->list.n != n) {
            error_throw("错误：eigenvalues 需要一个方阵");
        }
    }

    const char *lambda = "__lambda__";

    /* 构造 A - λI */
    Node **rows = cleanup_alloc(n * sizeof(Node *));
    for (int i = 0; i < n; i++) {
        Node **elems = cleanup_alloc(n * sizeof(Node *));
        for (int j = 0; j < n; j++) {
            Node *a_ij = node_clone(A->list.args[i]->list.args[j]);
            if (i == j) {
                Node *lam = node_sym(lambda);
                elems[j] = node_add(a_ij, node_neg(lam));
            } else {
                elems[j] = a_ij;
            }
        }
        rows[i] = node_vector(elems, n);
    }
    Node *A_minus_lambda = node_matrix(rows, n);

    /* det(A - λI) */
    Node *char_poly = det(A_minus_lambda);
    node_free(A_minus_lambda);

    /* 解 det = 0 关于 λ */
    Node *eq = node_eq(node_clone(char_poly), node_int(0));
    Node *raw = solve(eq, lambda);

    node_free(eq);
    node_free(char_poly);

    /* 把 __lambda__ 改成 lambda（用户友好） */
    Node *result = rename_lambda(raw);
    node_free(raw);

    return result;
}
/* v2.5：把 MPFR 数值还原成简单有理数。
   Durand-Kerner 只是数值迭代，直接 mpfr_get_d 会把 1/3 打成 0.3333333333，
   重根还会带 1e-12 量级的假虚部。这里用连分数在容差内找最简分数，
   找不到（真无理根）就返回 NULL，由调用方退回小数显示。 */
Node *node_from_mpfr_rational(mpfr_t v) {
    static const long long DEN_MAX = 100000LL;
    mpfr_t abs, best_err, t, cand, err;
    long long sgn = mpfr_signbit(v) ? -1LL : 1LL;
    long long best_p = 0, best_q = 1;
    int conv_done = 0;
    int prec = (int)mpfr_get_prec(v);
    if (prec < 64) prec = 64;

    MPFR_INIT2(abs, prec);
    MPFR_INIT2(best_err, prec);
    MPFR_INIT2(t, prec);
    MPFR_INIT2(cand, prec);
    MPFR_INIT2(err, prec);
    mpfr_abs(abs, v, MPFR_RNDN);
    mpfr_set_d(best_err, 1e-6, MPFR_RNDN);

    for (long long q = 1; q <= DEN_MAX; q++) {
        mpfr_set_si(t, q, MPFR_RNDN);
        mpfr_mul(t, abs, t, MPFR_RNDN);
        long long p = (long long)mpfr_get_si(t, MPFR_RNDN);
        /* 试 floor 与 ceil 两侧，避免 0.9999999 错过 1 */
        for (int k = 0; k < 2; k++) {
            long long pp = p + (k ? 1 : 0);
            if (pp < 0) continue;
            mpfr_set_si(cand, pp, MPFR_RNDN);
            mpfr_div_si(cand, cand, q, MPFR_RNDN);
            mpfr_sub(err, abs, cand, MPFR_RNDN);
            mpfr_abs(err, err, MPFR_RNDN);
            if (mpfr_cmp(err, best_err) < 0) {
                mpfr_set(best_err, err, MPFR_RNDN);
                best_p = pp; best_q = q;
                /* 已够精确就不必再扫更大的分母 */
                if (mpfr_cmp_d(err, 1e-12) < 0) { conv_done = 1; }
            }
            if (conv_done) break;
        }
    }
    MPFR_CLEAR(abs); MPFR_CLEAR(best_err); MPFR_CLEAR(t);
    MPFR_CLEAR(cand); MPFR_CLEAR(err);

    if (best_q == 0) return NULL;
    /* 容差：相对误差需优于 1e-9，否则认为是真无理根，不硬凑分数 */
    if (best_p == 0 && best_q == 1) {
        mpfr_t a; MPFR_INIT2(a, prec);
        mpfr_abs(a, v, MPFR_RNDN);
        int tiny = (mpfr_cmp_d(a, 1e-9) <= 0);
        MPFR_CLEAR(a);
        if (!tiny) return NULL;
        return node_int(0);
    }
    return node_rat_si((long)(sgn * best_p), (long)best_q);
}
