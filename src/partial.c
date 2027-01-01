/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* partial.c - 部分分式分解（v2.4：支持重因子）
 *
 * 旧版用留数法 P(r_i)/∏_{j≠i}(r_i-r_j)，遇到重根时分母为 0，
 * 会给出错误结果（例如 integrate(1/(x-1)^2, x) 曾输出一个溢出垃圾系数）。
 *
 * 现在按重数展开：
 *   P/Q = Σ_i Σ_{k=1..m_i} A_{i,k} / (x-r_i)^k
 *   G_i(x) = (x-r_i)^{m_i} P/Q = P(x) / ∏_{j≠i}(x-r_j)^{m_j}
 *   A_{i,k} = G_i^{(m_i-k)}(r_i) / (m_i-k)!
 * 用 diff 求高阶导数，全部走精确有理数，不引入浮点。
 */
#include <stdlib.h>
#include <string.h>
#include "partial.h"
#include "simplify.h"
#include "diff.h"
#include "poly.h"
#include "expand.h"
#include "error.h"
#include "cleanup.h"

#define PF_MAX_MULT   8
#define PF_MAX_TERMS  64

/* 用 val 替换表达式里的 var（新树） */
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
            Node **args = cleanup_alloc((size_t)n->list.n * sizeof(Node *));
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
            Node **args = cleanup_alloc((size_t)n->call.n * sizeof(Node *));
            for (int i = 0; i < n->call.n; i++)
                args[i] = subst_var(n->call.args[i], var, val);
            return node_call(n->call.fname, args, n->call.n);
        }
        case N_FUNC_DEF:
            return NULL;
    }
    return NULL;
}

static int contains_var(Node *n, const char *var) {
    if (!n) return 0;
    switch (n->type) {
        case N_SYM:  return strcmp(n->name, var) == 0;
        case N_FUNC: return contains_var(n->func.arg, var);
        case N_POW:  return contains_var(n->pow.base, var)
                          || contains_var(n->pow.exp, var);
        case N_EQ:   return contains_var(n->eq.lhs, var)
                          || contains_var(n->eq.rhs, var);
        case N_ADD: case N_MUL: case N_VECTOR: case N_MATRIX:
            for (int i = 0; i < n->list.n; i++)
                if (contains_var(n->list.args[i], var)) return 1;
            return 0;
        case N_CALL:
            for (int i = 0; i < n->call.n; i++)
                if (contains_var(n->call.args[i], var)) return 1;
            return 0;
        default: return 0;
    }
}

static int is_number(Node *n) {
    return n && (n->type == N_INT || n->type == N_RAT || n->type == N_REAL);
}

/* 从线性因子提取 (a·x + b) 的根 r = -b/a，并返回首项系数 a。
   v2.4：factor 会把 (x-1)^4 拆成 (x-1)^2·(-x+1)^2，后者首项系数是 -1；
   只认首一形式会让分解整体失败，进而让积分器掉进慢速的分部积分递归。 */
static Node *extract_root_scaled(Node *factor, const char *var,
                                 Node **scale_out) {
    if (scale_out) *scale_out = NULL;
    if (factor->type == N_SYM && strcmp(factor->name, var) == 0) {
        if (scale_out) *scale_out = node_int(1);
        return node_int(0);
    }
    if (factor->type != N_ADD) return NULL;

    Node *a = NULL;      /* var 的系数 */
    Node *b = NULL;      /* 常数项之和 */
    int seen_var = 0;
    for (int i = 0; i < factor->list.n; i++) {
        Node *t = factor->list.args[i];
        if (t->type == N_SYM && strcmp(t->name, var) == 0) {
            if (seen_var) return NULL;
            seen_var = 1;
            a = node_int(1);
            continue;
        }
        if (t->type == N_MUL && t->list.n == 2) {
            Node *c = NULL;
            if (is_number(t->list.args[0])
                && t->list.args[1]->type == N_SYM
                && strcmp(t->list.args[1]->name, var) == 0) {
                c = t->list.args[0];
            } else if (t->list.args[0]->type == N_SYM
                       && strcmp(t->list.args[0]->name, var) == 0
                       && is_number(t->list.args[1])) {
                c = t->list.args[1];
            }
            if (c) {
                if (seen_var) return NULL;
                seen_var = 1;
                a = node_clone(c);
                continue;
            }
        }
        if (!is_number(t)) return NULL;
        b = b ? simplify(node_add(b, node_clone(t))) : node_clone(t);
    }
    if (!seen_var) return NULL;
    if (!b) b = node_int(0);
    if (!is_number(b)) { node_free(a); return NULL; }

    Node *r = simplify(node_mul(node_neg(b),
                                node_pow(node_clone(a), node_int(-1))));
    if (scale_out) *scale_out = a;
    else node_free(a);
    return r;
}

/* 解析 (a·x+b)^m：返回归一化根 r、重数 m、以及 a^m（供常数吸收）。 */
static int factor_root_pow(Node *f, const char *var,
                           Node **root_out, int *m_out, Node **scale_out) {
    Node *base = f;
    long long e = 1;
    if (f->type == N_POW) {
        if (f->pow.exp->type != N_INT || f->pow.exp->i < 1
            || f->pow.exp->i > PF_MAX_MULT) return 0;
        e = f->pow.exp->i;
        base = f->pow.base;
    }
    Node *a = NULL;
    Node *r = extract_root_scaled(base, var, &a);
    if (!r) return 0;
    *root_out = r;
    *m_out = (int)e;
    *scale_out = e == 1 ? a : node_pow(a, node_int(e));
    return 1;
}


int partial_fraction_decompose(Node *P, Node *Q, const char *var,
                               PFTerm **terms_out, int *n_out) {
    *terms_out = NULL;
    *n_out = 0;
    if (!P || !Q || !var) return 0;

    Node **fac;
    int nf;
    int need_free_fac = 0;
    if (Q->type == N_MUL) {
        nf = Q->list.n;
        fac = Q->list.args;
    } else {
        nf = 1;
        fac = cleanup_alloc(sizeof(Node *));
        fac[0] = Q;
        need_free_fac = 1;
    }

    Node **roots = cleanup_alloc((size_t)nf * sizeof(Node *));
    int *mult = cleanup_alloc((size_t)nf * sizeof(int));
    Node **monic = cleanup_alloc((size_t)nf * sizeof(Node *));
    Node *const_den = node_int(1);
    int n = 0, nm = 0, ok = 1;

    for (int i = 0; i < nf && ok; i++) {
        Node *f = fac[i];
        if (!contains_var(f, var)) {
            if (!is_number(f)) { ok = 0; break; }
            const_den = node_mul(const_den, node_clone(f));
            continue;
        }
        Node *r;
        int m;
        Node *scale;
        if (!factor_root_pow(f, var, &r, &m, &scale)) { ok = 0; break; }
        /* (a·x+b)^m = a^m · (x-r)^m：a^m 作为常数因子吸收进分子 */
        const_den = node_mul(const_den, scale);
        Node *lin = node_add(node_sym(var), node_neg(node_clone(r)));
        monic[nm++] = node_pow(lin, node_int(m));
        int found = -1;
        for (int j = 0; j < n; j++) {
            if (node_same(roots[j], r)) { found = j; break; }
        }
        if (found >= 0) {
            mult[found] += m;
            if (mult[found] > PF_MAX_MULT) ok = 0;
            node_free(r);
        } else {
            roots[n] = r;
            mult[n] = m;
            n++;
        }
    }

    if (!ok || n == 0) {
        for (int i = 0; i < n; i++) node_free(roots[i]);
        cleanup_free(roots); cleanup_free(mult); cleanup_free(monic);
        if (need_free_fac) cleanup_free(fac);
        return 0;
    }

    int total = 0;
    for (int i = 0; i < n; i++) total += mult[i];
    if (total + 1 > PF_MAX_TERMS) {
        for (int i = 0; i < n; i++) node_free(roots[i]);
        cleanup_free(roots); cleanup_free(mult); cleanup_free(monic);
        if (need_free_fac) cleanup_free(fac);
        return 0;
    }

    /* Q = const_den · Q_monic；先把常数因子吸收进分子 */
    Node *Q_monic = node_int(1);
    for (int i = 0; i < nm; i++)
        Q_monic = node_mul(Q_monic, node_clone(monic[i]));
    Q_monic = simplify(Q_monic);
    Node *P0 = simplify(node_mul(node_clone(P),
                                 node_pow(const_den, node_int(-1))));

    /* v2.4：假分式先做多项式长除法 P0/Q_monic = S + R/Q_monic。
       仅当 P0 确实是关于 var 的多项式（系数不含 var）时才做；
       含 sin(x) 之类时会把非多项式成分误当常数，必须保守失败。 */
    Node *poly_part = NULL;
    Node *P_use = NULL;
    Poly *PP = poly_from_expr(P0, var);
    Poly *QQ = poly_from_expr(Q_monic, var);
    int p_is_poly = PP ? 1 : 0;
    if (PP) {
        for (int i = 0; i <= PP->degree; i++)
            if (contains_var(PP->coeffs[i], var)) p_is_poly = 0;
    }
    int improper = PP && QQ && QQ->degree > 0 && PP->degree >= QQ->degree;

    if (improper && !p_is_poly) {
        if (PP) poly_free(PP);
        if (QQ) poly_free(QQ);
        for (int i = 0; i < n; i++) node_free(roots[i]);
        cleanup_free(roots); cleanup_free(mult); cleanup_free(monic);
        if (need_free_fac) cleanup_free(fac);
        return 0;                       /* 不给假分式错误答案 */
    }
    if (improper) {
        Poly *rem = NULL;
        Poly *quot = poly_div(PP, QQ, &rem);
        if (quot && rem) {
            poly_part = simplify(poly_to_expr(quot, var));
            P_use = simplify(poly_to_expr(rem, var));
        } else {
            P_use = node_clone(P0);
        }
        if (quot) poly_free(quot);
        if (rem) poly_free(rem);
    } else {
        P_use = node_clone(P0);
    }
    if (PP) poly_free(PP);
    if (QQ) poly_free(QQ);

    PFTerm *terms = cleanup_alloc((size_t)(total + 1) * sizeof(PFTerm));
    int t = 0;

    for (int i = 0; i < n; i++) {
        /* G_i(x) = P_use(x) / ∏_{j≠i}(x-r_j)^{m_j} */
        Node *G = node_clone(P_use);
        for (int j = 0; j < n; j++) {
            if (j == i) continue;
            Node *lin = node_add(node_sym(var),
                                 node_neg(node_clone(roots[j])));
            G = node_mul(G, node_pow(lin, node_int(-mult[j])));
        }
        G = simplify(G);

        Node *cur = G;                 /* 第 d 阶导数 */
        long long fact = 1;            /* d! */
        for (int d = 0; d < mult[i]; d++) {
            if (d > 0) {
                fact *= d;
                cur = simplify(diff(cur, var));
            }
            Node *val = simplify(subst_var(cur, var, roots[i]));
            Node *A = simplify(node_mul(val, node_rat_si(1, (long)fact)));
            terms[t].root = node_clone(roots[i]);
            terms[t].coeff = A;
            terms[t].power = mult[i] - d;
            t++;
        }
    }

    /* power == 0 是约定：coeff 为多项式部分（不是分式） */
    if (poly_part) {
        terms[t].root = NULL;
        terms[t].coeff = poly_part;
        terms[t].power = 0;
        t++;
    }

    for (int i = 0; i < n; i++) node_free(roots[i]);
    cleanup_free(roots); cleanup_free(mult); cleanup_free(monic);
    if (need_free_fac) cleanup_free(fac);

    *terms_out = terms;
    *n_out = t;
    return 1;
}

Node *partial_fraction(Node *P, Node *Q, const char *var) {
    PFTerm *terms;
    int n;
    if (!partial_fraction_decompose(P, Q, var, &terms, &n)) {
        error_throw("错误：分母必须是 (x - a) 形式的线性因子之积"
                    "（支持重因子，重数上限 %d）", PF_MAX_MULT);
        return NULL;
    }

    Node *result = node_int(0);
    for (int i = 0; i < n; i++) {
        Node *term;
        if (terms[i].power == 0) {
            term = node_clone(terms[i].coeff);
        } else {
            Node *lin = node_add(node_sym(var),
                                 node_neg(node_clone(terms[i].root)));
            term = node_mul(node_clone(terms[i].coeff),
                            node_pow(lin, node_int(-terms[i].power)));
        }
        result = simplify(node_add(result, term));
    }

    for (int i = 0; i < n; i++) {
        if (terms[i].root) node_free(terms[i].root);
        node_free(terms[i].coeff);
    }
    cleanup_free(terms);
    return result;
}
