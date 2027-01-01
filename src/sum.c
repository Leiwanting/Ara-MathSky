/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* sum.c - 符号求和闭式（v2.2）
 *
 * 支持两类精确闭式，都走 GMP 有理数，不经过 double：
 *
 *   1) 多项式 P(k)（含 (k+1)^2、2k、k^2+2k+1 这类）
 *      用平移 m = k - lo 把 P(k) 改写成 Q(m)，再用
 *        F_j(n) = Σ_{m=0}^{n-1} m^j
 *      的递推（由 Σ[(m+1)^{j+1} - m^{j+1}] = n^{j+1} 推出）：
 *        (j+1) F_j(n) = n^{j+1} - Σ_{i<j} C(j+1,i) F_i(n)
 *      F_j 是关于 n 的 j+1 次有理系数多项式，Horner 求值即可。
 *
 *   2) 等比型 c·r^k（r 为有理数、指数是求和变量的一次式）
 *
 * 其余形式返回 NULL，交给逐项迭代（仍然精确，但有迭代上限）。
 */
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include "sum.h"
#include "number.h"
#include "simplify.h"
#include "expand.h"
#include "error.h"
#include "cleanup.h"

#define MAXD 24
#define QLEN (MAXD + 3)

typedef struct {
    mpq_t c[QLEN];
} QPoly;

static void qp_init(QPoly *p) {
    for (int i = 0; i < QLEN; i++) { rat_init(p->c[i]); mpq_set_ui(p->c[i], 0, 1); }
}
static void qp_clear(QPoly *p) {
    for (int i = 0; i < QLEN; i++) rat_clear(p->c[i]);
}
static void qp_add_scaled(QPoly *a, QPoly *b, long long s) {
    Rational t;
    rat_init(t);
    for (int i = 0; i < QLEN; i++) {
        mpq_set_si(t, s, 1);
        mpq_mul(t, t, b->c[i]);
        mpq_add(a->c[i], a->c[i], t);
    }
    rat_clear(t);
}
static void qp_eval(const QPoly *p, long long n, Rational out) {
    Rational t;
    rat_init(t);
    mpq_set_ui(out, 0, 1);
    for (int k = QLEN - 1; k >= 0; k--) {
        mpq_set_si(t, n, 1);
        mpq_mul(out, out, t);
        mpq_add(out, out, p->c[k]);
    }
    rat_clear(t);
}

static long long binom_ll(int n, int k) {
    if (k < 0 || k > n) return 0;
    long long r = 1;
    for (int i = 1; i <= k; i++) r = r * (n - i + 1) / i;
    return r;
}

/* out = base^exp（base 为整数，exp 非负） */
static void qpow_si(Rational out, long long base, int exp) {
    mpz_t b;
    mpz_init(b);
    mpz_set_si(b, base);
    mpz_pow_ui(mpq_numref(out), b, (unsigned long)exp);
    mpz_clear(b);
    mpz_set_ui(mpq_denref(out), 1);
}

static void qset_ll(Rational r, long long v) { mpq_set_si(r, v, 1); }

/* ---- 从表达式抽取关于 var 的数值多项式系数 ---- */
static int ex_poly(Node *n, const char *var, mpq_t *c, int maxdeg);
static void conv_mul(mpq_t *a, mpq_t *b, mpq_t *out, int maxdeg) {
    for (int i = 0; i <= maxdeg; i++) mpq_set_ui(out[i], 0, 1);
    Rational t;
    rat_init(t);
    for (int i = 0; i <= maxdeg; i++) {
        if (mpq_sgn(a[i]) == 0) continue;
        for (int j = 0; i + j <= maxdeg; j++) {
            if (mpq_sgn(b[j]) == 0) continue;
            mpq_mul(t, a[i], b[j]);
            mpq_add(out[i + j], out[i + j], t);
        }
    }
    rat_clear(t);
}

static int ex_poly(Node *n, const char *var, mpq_t *c, int maxdeg) {
    if (!n) return 0;
    switch (n->type) {
        case N_INT: {
            Rational t; rat_init(t); qset_ll(t, n->i);
            mpq_add(c[0], c[0], t); rat_clear(t);
            return 1;
        }
        case N_RAT:
            mpq_add(c[0], c[0], n->r);
            return 1;
        case N_SYM:
            if (strcmp(n->name, var) != 0) return 0;
            { Rational t; rat_init(t); mpq_set_ui(t, 1, 1);
              mpq_add(c[1], c[1], t); rat_clear(t); }
            return 1;
        case N_ADD:
            for (int i = 0; i < n->list.n; i++)
                if (!ex_poly(n->list.args[i], var, c, maxdeg)) return 0;
            return 1;
        case N_MUL: {
            mpq_t acc[QLEN], rhs[QLEN], prod[QLEN];
            for (int i = 0; i <= maxdeg; i++) {
                rat_init(acc[i]); rat_init(rhs[i]); rat_init(prod[i]);
                mpq_set_ui(acc[i], 0, 1);
            }
            mpq_set_ui(acc[0], 1, 1);
            int ok = 1;
            for (int k = 0; k < n->list.n && ok; k++) {
                for (int i = 0; i <= maxdeg; i++) mpq_set_ui(rhs[i], 0, 1);
                ok = ex_poly(n->list.args[k], var, rhs, maxdeg);
                if (ok) {
                    conv_mul(acc, rhs, prod, maxdeg);
                    for (int i = 0; i <= maxdeg; i++) mpq_set(acc[i], prod[i]);
                }
            }
            if (ok) for (int i = 0; i <= maxdeg; i++) mpq_add(c[i], c[i], acc[i]);
            for (int i = 0; i <= maxdeg; i++) {
                rat_clear(acc[i]); rat_clear(rhs[i]); rat_clear(prod[i]);
            }
            return ok;
        }
        case N_POW: {
            if (n->pow.exp->type != N_INT || n->pow.exp->i < 0
                || n->pow.exp->i > maxdeg) return 0;
            int e = (int)n->pow.exp->i;
            mpq_t base[QLEN], acc[QLEN], prod[QLEN];
            for (int i = 0; i <= maxdeg; i++) {
                rat_init(base[i]); rat_init(acc[i]); rat_init(prod[i]);
                mpq_set_ui(acc[i], 0, 1); mpq_set_ui(base[i], 0, 1);
            }
            int ok = ex_poly(n->pow.base, var, base, maxdeg);
            mpq_set_ui(acc[0], 1, 1);
            for (int p = 0; p < e && ok; p++) {
                conv_mul(acc, base, prod, maxdeg);
                for (int i = 0; i <= maxdeg; i++) mpq_set(acc[i], prod[i]);
            }
            if (ok) for (int i = 0; i <= maxdeg; i++) mpq_add(c[i], c[i], acc[i]);
            for (int i = 0; i <= maxdeg; i++) {
                rat_clear(base[i]); rat_clear(acc[i]); rat_clear(prod[i]);
            }
            return ok;
        }
        default:
            return 0;   /* 常数 pi/e/i、函数、除法、负指数……都不是数值多项式 */
    }
}

/* ---- 等比型 c·r^k ---- */
static int ex_geometric(Node *e, const char *var,
                        Rational coef, Rational ratio) {
    /* 先把 N_MUL 的因子拆开：一个 r^k，其余乘成系数 */
    Node **factors = NULL;
    int nf = 0;
    if (e->type == N_MUL) { factors = e->list.args; nf = e->list.n; }
    else { factors = &e; nf = 1; }

    int found = 0;
    mpq_set_ui(coef, 1, 1);
    for (int i = 0; i < nf; i++) {
        Node *f = factors[i];
        Node *base = NULL, *exp = NULL;
        if (f->type == N_POW) { base = f->pow.base; exp = f->pow.exp; }
        /* 指数必须是 var 本身，或 const*var 且 const==1 */
        int exp_is_var = 0;
        if (exp) {
            if (exp->type == N_SYM && strcmp(exp->name, var) == 0)
                exp_is_var = 1;
            else if (exp->type == N_MUL && exp->list.n == 2
                     && exp->list.args[0]->type == N_INT
                     && exp->list.args[0]->i == 1
                     && exp->list.args[1]->type == N_SYM
                     && strcmp(exp->list.args[1]->name, var) == 0)
                exp_is_var = 1;
        }
        if (!exp_is_var || !base) {
            /* 必须是与 var 无关的数字，乘进系数 */
            if (f->type == N_INT) {
                Rational t; rat_init(t); qset_ll(t, f->i);
                mpq_mul(coef, coef, t); rat_clear(t);
            } else if (f->type == N_RAT) {
                mpq_mul(coef, coef, f->r);
            } else return 0;
            continue;
        }
        if (found) return 0;
        if (base->type == N_INT) qset_ll(ratio, base->i);
        else if (base->type == N_RAT) mpq_set(ratio, base->r);
        else return 0;
        found = 1;
    }
    return found;
}

Node *sum_closed_form(Node *expr, const char *var,
                      long long lo, long long hi) {
    if (hi < lo) return NULL;
    unsigned long long iters =
        (unsigned long long)hi - (unsigned long long)lo + 1ULL;
    if (iters > 100000ULL) return NULL;
    long long n = (long long)iters;

    Node *e = expand(node_clone(expr));
    if (!e) return NULL;
    e = simplify(e);

    /* ---- 先是多项式 ---- */
    mpq_t c[MAXD + 1];
    for (int i = 0; i <= MAXD; i++) { rat_init(c[i]); mpq_set_ui(c[i], 0, 1); }
    int ok = ex_poly(e, var, c, MAXD);
    int deg = -1;
    if (ok) {
        for (int i = 0; i <= MAXD; i++)
            if (mpq_sgn(c[i]) != 0) deg = i;
        if (deg < 0) deg = 0;   /* 零多项式 */
    }

    if (ok) {
        /* 造 F_j 表 */
        QPoly F[MAXD + 1];
        for (int j = 0; j <= MAXD; j++) qp_init(&F[j]);

        /* F_0(n) = n */
        mpq_set_ui(F[0].c[1], 1, 1);
        for (int j = 1; j <= MAXD; j++) {
            /* RHS = n^{j+1} - Σ_{i<j} C(j+1,i) F_i */
            mpq_set_ui(F[j].c[j + 1], 1, 1);
            for (int i = 0; i < j; i++)
                qp_add_scaled(&F[j], &F[i], -binom_ll(j + 1, i));
            Rational div;
            rat_init(div);
            mpq_set_si(div, j + 1, 1);
            for (int k = 0; k < QLEN; k++) mpq_div(F[j].c[k], F[j].c[k], div);
            rat_clear(div);
        }

        /* 平移：d_i = Σ_{j>=i} c_j · C(j,i) · lo^{j-i} */
        mpq_t d[MAXD + 1];
        for (int i = 0; i <= MAXD; i++) { rat_init(d[i]); mpq_set_ui(d[i], 0, 1); }
        Rational t, pw;
        rat_init(t); rat_init(pw);
        for (int i = 0; i <= deg; i++) {
            for (int j = i; j <= deg; j++) {
                qpow_si(pw, lo, j - i);
                mpq_set_si(t, binom_ll(j, i), 1);
                mpq_mul(t, t, pw);
                mpq_mul(t, t, c[j]);
                mpq_add(d[i], d[i], t);
            }
        }
        rat_clear(t); rat_clear(pw);

        Rational total, fj;
        rat_init(total); rat_init(fj);
        mpq_set_ui(total, 0, 1);
        for (int i = 0; i <= deg; i++) {
            if (mpq_sgn(d[i]) == 0) continue;
            qp_eval(&F[i], n, fj);
            mpq_mul(fj, fj, d[i]);
            mpq_add(total, total, fj);
        }

        Node *out;
        if (mpz_cmp_ui(mpq_denref(total), 1) == 0
            && mpz_fits_slong_p(mpq_numref(total)))
            out = node_int(mpz_get_si(mpq_numref(total)));
        else
            out = node_rat(total);

        rat_clear(total); rat_clear(fj);
        for (int i = 0; i <= MAXD; i++) rat_clear(d[i]);
        for (int j = 0; j <= MAXD; j++) qp_clear(&F[j]);
        for (int i = 0; i <= MAXD; i++) rat_clear(c[i]);
        node_free(e);
        return out;
    }

    for (int i = 0; i <= MAXD; i++) rat_clear(c[i]);

    /* ---- 再试等比型 ---- */
    if (lo > 100000LL || lo < -100000LL || hi > 100000LL || hi < -100000LL) {
        node_free(e);
        return NULL;
    }
    Rational coef, ratio;
    rat_init(coef); rat_init(ratio);
    int geo = ex_geometric(e, var, coef, ratio);
    if (!geo) {
        rat_clear(coef); rat_clear(ratio);
        node_free(e);
        return NULL;
    }

    Rational total, t, rlo, rn, one, rminus;
    rat_init(total); rat_init(t); rat_init(rlo); rat_init(rn);
    rat_init(one); rat_init(rminus);
    mpq_set_ui(one, 1, 1);
    mpq_sub(rminus, ratio, one);

    if (mpq_sgn(rminus) == 0) {
        /* r = 1 -> coef * n */
        mpq_set_si(total, n, 1);
        mpq_mul(total, total, coef);
    } else {
        /* r^lo：lo 可能为负，分子分母分别做整数幂 */
        {
            mpz_t bn, bd;
            mpz_init(bn); mpz_init(bd);
            mpz_set(bn, mpq_numref(ratio));
            mpz_set(bd, mpq_denref(ratio));
            if (lo >= 0) {
                mpz_pow_ui(mpq_numref(rlo), bn, (unsigned long)lo);
                mpz_pow_ui(mpq_denref(rlo), bd, (unsigned long)lo);
            } else {
                mpz_pow_ui(mpq_denref(rlo), bn, (unsigned long)(-lo));
                mpz_pow_ui(mpq_numref(rlo), bd, (unsigned long)(-lo));
            }
            mpz_clear(bn); mpz_clear(bd);
            mpq_canonicalize(rlo);
        }
        {
            mpz_t bn, bd;
            mpz_init(bn); mpz_init(bd);
            mpz_set(bn, mpq_numref(ratio));
            mpz_set(bd, mpq_denref(ratio));
            mpz_pow_ui(mpq_numref(rn), bn, (unsigned long)n);
            mpz_pow_ui(mpq_denref(rn), bd, (unsigned long)n);
            mpz_clear(bn); mpz_clear(bd);
            mpq_canonicalize(rn);
        }
        mpq_sub(t, rn, one);            /* r^n - 1 */
        mpq_div(t, t, rminus);          /* (r^n-1)/(r-1) */
        mpq_mul(total, rlo, t);
        mpq_mul(total, total, coef);
    }

    Node *out;
    if (mpz_cmp_ui(mpq_denref(total), 1) == 0
        && mpz_fits_slong_p(mpq_numref(total)))
        out = node_int(mpz_get_si(mpq_numref(total)));
    else
        out = node_rat(total);

    rat_clear(total); rat_clear(t); rat_clear(rlo); rat_clear(rn);
    rat_clear(one); rat_clear(rminus);
    rat_clear(coef); rat_clear(ratio);
    node_free(e);
    return out;
}
