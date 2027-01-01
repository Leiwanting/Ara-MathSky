/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* integrate.c - 积分 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "integrate.h"
#include "diff.h"
#include "simplify.h"
#include "expand.h"
#include "factor.h"
#include "partial.h"
#include "poly.h"
#include "error.h"

#include "cleanup.h"
static int g_integrate_depth = 0;
#define INTEGRATE_MAX_DEPTH 16
#define INTEGRATE_MAX_NODES 1200
#define INTEGRATE_MAX_DEN_DEG 12
#define INTEGRATE_MAX_MULT 8       /* 与 partial.c 的 PF_MAX_MULT 一致 */

static char *make_tmpvar(void) {
    static int counter = 0;
    char buf[64];
    snprintf(buf, sizeof(buf), "__AraU_%d__", counter++);
    return cleanup_strdup(buf);
}

static int is_var(Node *n, const char *var) {
    return n->type == N_SYM && strcmp(n->name, var) == 0;
}

static int is_const_wrt(Node *n, const char *var) {
    if (!n) return 1;
    switch (n->type) {
        case N_INT:
        case N_RAT:
        case N_REAL:
        case N_CONST:
            return 1;
        case N_SYM:
            return strcmp(n->name, var) != 0;
        case N_FUNC:
            return is_const_wrt(n->func.arg, var);
        case N_ADD:
        case N_MUL:
            for (int i = 0; i < n->list.n; i++)
                if (!is_const_wrt(n->list.args[i], var)) return 0;
            return 1;
        case N_POW:
            return is_const_wrt(n->pow.base, var)
                && is_const_wrt(n->pow.exp, var);
        case N_VECTOR:
        case N_MATRIX:
            return 0;
        default:
            return 0;
    }
}

static int contains_var(Node *n, const char *var) {
    if (!n) return 0;
    if (n->type == N_SYM && strcmp(n->name, var) == 0) return 1;
    switch (n->type) {
        case N_ADD:
        case N_MUL:
        case N_VECTOR:
        case N_MATRIX:
            for (int i = 0; i < n->list.n; i++)
                if (contains_var(n->list.args[i], var)) return 1;
            return 0;
        case N_POW:
            return contains_var(n->pow.base, var)
                || contains_var(n->pow.exp, var);
        case N_FUNC:
            return contains_var(n->func.arg, var);
        case N_EQ:
            return contains_var(n->eq.lhs, var) || contains_var(n->eq.rhs, var);
        case N_CALL:
            for (int i = 0; i < n->call.n; i++)
                if (contains_var(n->call.args[i], var)) return 1;
            return 0;
        default:
            return 0;
    }
}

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

static int extract_linear(Node *arg, const char *var, Node **coef_out) {
    if (is_var(arg, var)) {
        *coef_out = node_int(1);
        return 1;
    }
    if (arg->type == N_MUL) {
        Node *cpart = NULL;
        int has_var = 0;
        for (int i = 0; i < arg->list.n; i++) {
            Node *f = arg->list.args[i];
            if (is_var(f, var)) {
                has_var = 1;
            } else if (is_const_wrt(f, var)) {
                if (cpart) cpart = node_mul(cpart, node_clone(f));
                else cpart = node_clone(f);
            } else {
                if (cpart) node_free(cpart);
                return 0;
            }
        }
        if (!has_var) {
            if (cpart) node_free(cpart);
            return 0;
        }
        *coef_out = cpart ? cpart : node_int(1);
        return 1;
    }
    if (arg->type == N_ADD) {
        Node *var_part = NULL;
        for (int i = 0; i < arg->list.n; i++) {
            Node *t = arg->list.args[i];
            if (is_const_wrt(t, var)) continue;
            if (var_part) {
                return 0;
            }
            var_part = t;
        }
        if (!var_part) return 0;
        Node *c;
        if (!extract_linear(var_part, var, &c)) return 0;
        *coef_out = c;
        return 1;
    }
    return 0;
}


static Node *integrate_inner(Node *expr, const char *var);

/* 提取二次系数 a, b, c（Rational，已 init，调用方 rat_clear）。
   成功返回 1，失败返回 0。 */
static int extract_quadratic_coeffs(Node *den, const char *var,
                                     Rational *a_out,
                                     Rational *b_out,
                                     Rational *c_out) {
    Node *den_e = expand(node_clone(den));
    den_e = simplify(den_e);

    Node *d1 = diff(den_e, var);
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
    int is_const_d2 = (check->type == N_INT && check->i == 0)
                   || (check->type == N_RAT && mpq_sgn(check->r) == 0);
    node_free(check);
    node_free(d2);

    if (!is_const_d2) {
        node_free(d2_at_0);
        node_free(den_e);
        return 0;
    }

    /* a = d2_at_0 / 2 */
    Rational half;
    rat_init(half);
    rat_set_si(half, 1, 2);
    Node *a_node = simplify(node_mul(node_clone(d2_at_0),
                                     node_rat(half)));
    node_free(d2_at_0);
    rat_clear(half);   /* node_rat 已经把值复制走，这里必须配对 clear */

    if (a_node->type != N_INT && a_node->type != N_RAT) {
        node_free(a_node);
        node_free(den_e);
        return 0;
    }

    /* b = d1(0) */
    Node *dF = diff(den_e, var);
    dF = simplify(dF);
    Node *zero2 = node_int(0);
    Node *b_node = subst_var(dF, var, zero2);
    node_free(zero2);
    b_node = simplify(b_node);
    node_free(dF);

    /* c = den_e(0) */
    Node *zero3 = node_int(0);
    Node *c_node = subst_var(den_e, var, zero3);
    node_free(zero3);
    c_node = simplify(c_node);

    node_free(den_e);

    if ((b_node->type != N_INT && b_node->type != N_RAT)
        || (c_node->type != N_INT && c_node->type != N_RAT)) {
        node_free(a_node); node_free(b_node); node_free(c_node);
        return 0;
    }

    rat_init(*a_out);
    rat_init(*b_out);
    rat_init(*c_out);
    if (a_node->type == N_INT) rat_from_int(*a_out, a_node->i);
    else rat_set(*a_out, a_node->r);
    if (b_node->type == N_INT) rat_from_int(*b_out, b_node->i);
    else rat_set(*b_out, b_node->r);
    if (c_node->type == N_INT) rat_from_int(*c_out, c_node->i);
    else rat_set(*c_out, c_node->r);

    node_free(a_node); node_free(b_node); node_free(c_node);
    return 1;
}

static Node *try_arctan_form(Node *expr, const char *var) {
    Node *num;
    Node *den;

    if (expr->type == N_POW
        && expr->pow.exp->type == N_INT
        && expr->pow.exp->i == -1
        && contains_var(expr->pow.base, var)) {
        num = node_int(1);
        den = node_clone(expr->pow.base);
    } else if (expr->type == N_MUL) {
        den = NULL;
        Node *num_parts = NULL;
        for (int i = 0; i < expr->list.n; i++) {
            Node *f = expr->list.args[i];
            if (f->type == N_POW
                && f->pow.exp->type == N_INT
                && f->pow.exp->i == -1
                && contains_var(f->pow.base, var)) {
                if (den) {
                    node_free(den);
                    if (num_parts) node_free(num_parts);
                    return NULL;
                }
                den = node_clone(f->pow.base);
            } else {
                Node *fc = node_clone(f);
                num_parts = num_parts ? node_mul(num_parts, fc) : fc;
            }
        }
        if (!den) {
            if (num_parts) node_free(num_parts);
            return NULL;
        }
        num = num_parts ? num_parts : node_int(1);
    } else {
        return NULL;
    }

    Rational a, b, c;
    if (!extract_quadratic_coeffs(den, var, &a, &b, &c)) {
        node_free(num);
        node_free(den);
        return NULL;
    }
    node_free(den);

    /* 判别式 D = b² - 4ac */
    Rational b2, four, four_ac, D;
    rat_init(b2); rat_init(four); rat_init(four_ac); rat_init(D);
    rat_mul(b2, b, b);
    rat_from_int(four, 4);
    Rational tmp;
    rat_init(tmp);
    rat_mul(tmp, four, a);
    rat_mul(four_ac, tmp, c);
    rat_sub(D, b2, four_ac);
    rat_clear(tmp);

    if (mpq_sgn(D) >= 0) {
        rat_clear(a); rat_clear(b); rat_clear(c);
        rat_clear(b2); rat_clear(four); rat_clear(four_ac); rat_clear(D);
        node_free(num);
        return NULL;
    }

    /* a ≠ 0 已由 extract_quadratic_coeffs 保证 */
    /* two_a = 2a */
    Rational two_a;
    rat_init(two_a);
    rat_from_int(two_a, 2);
    rat_mul(two_a, two_a, a);

    /* b_over_2a = b / two_a */
    Rational b_over_2a;
    rat_init(b_over_2a);
    rat_div(b_over_2a, b, two_a);

    /* neg_D = -D */
    Rational neg_D;
    rat_init(neg_D);
    mpq_neg(neg_D, D);

    /* four_a2 = 4a² */
    Rational four_a2, a2;
    rat_init(four_a2); rat_init(a2);
    rat_mul(a2, a, a);
    rat_from_int(four_a2, 4);
    rat_mul(four_a2, four_a2, a2);
    rat_clear(a2);

    /* k2 = -D / (4a²) */
    Rational k2;
    rat_init(k2);
    rat_div(k2, neg_D, four_a2);

    /* k = sqrt(k2) */
    Node *k2_node = node_rat(k2);
    Node *k_node = node_func("sqrt", k2_node);
    k_node = simplify(k_node);

    /* num / a */
    Node *a_node = node_rat(a);
    Node *num_over_a = simplify(node_mul(num,
                                          node_pow(a_node, node_int(-1))));

    /* u = x + b/(2a) */
    Node *b2a_node = node_rat(b_over_2a);
    Node *u = node_add(node_sym(var), b2a_node);

    /* u / k */
    Node *inv_k = node_pow(node_clone(k_node), node_int(-1));
    Node *u_over_k = simplify(node_mul(u, inv_k));

    /* atan(u/k) */
    Node *atan_uk = node_func("atan", u_over_k);

    /* (1/k) * atan(u/k) */
    Node *inv_k2 = node_pow(node_clone(k_node), node_int(-1));
    Node *term = simplify(node_mul(inv_k2, atan_uk));

    /* (num/a) * term */
    Node *result = simplify(node_mul(num_over_a, term));

    rat_clear(a); rat_clear(b); rat_clear(c);
    rat_clear(b2); rat_clear(four); rat_clear(four_ac); rat_clear(D);
    rat_clear(two_a); rat_clear(b_over_2a);
    rat_clear(neg_D); rat_clear(four_a2); rat_clear(k2);
    node_free(k_node);

    return result;
}

/* 把 expr 视为乘积，拆成 num / den：
   含 var 的负整数幂因子进 den（指数取反），其余进 num。
   这样 num 恒为「分子多项式」，不会出现 simplify 约不掉的分式
   —— 例如 1/(x^2-1)·(x-1)(x+1) 化简器约不成 1，代入根就会除零。
   返回 0 表示遇到无法处理的结构（顶层 N_ADD 交给外层逐项积分）。 */
static int collect_split(Node *expr, const char *var,
                         Node **num_out, Node **den_out, int *has_out) {
    if (!expr) return 0;
    if (expr->type == N_MUL) {
        for (int i = 0; i < expr->list.n; i++)
            if (!collect_split(expr->list.args[i], var,
                               num_out, den_out, has_out)) return 0;
        return 1;
    }
    if (expr->type == N_POW
        && expr->pow.exp->type == N_INT
        && expr->pow.exp->i < 0
        && contains_var(expr->pow.base, var)) {
        long long k = -expr->pow.exp->i;
        if (k > 32) return 0;
        /* k==1 直接用底数，别包一层 ^1：次数探测和 factor 都更快 */
        Node *d = k == 1 ? node_clone(expr->pow.base)
                         : node_pow(node_clone(expr->pow.base), node_int(k));
        *den_out = node_mul(*den_out, d);
        *has_out = 1;
        return 1;
    }
    /* N_ADD 也可以作为「分子多项式」因子（如 (x^2+1)/(x-1)）。
       真正需要交给外层逐项积分的和式，会因为 den 为空而自然返回 NULL。 */
    *num_out = node_mul(*num_out, node_clone(expr));
    return 1;
}

/* 语法层探测多项式次数，用于拦截高次分母。
   返回 -1 表示「看不出来」（如 (x-1)^4 这种幂底是和式），
   此时表达式规模通常不大，交给 factor 正常处理。 */
static int den_degree_hint(Node *n, const char *var) {
    if (!n) return 0;
    switch (n->type) {
        case N_INT: case N_RAT: case N_REAL: case N_CONST:
            return 0;
        case N_SYM:
            return strcmp(n->name, var) == 0 ? 1 : 0;
        case N_POW:
            if (n->pow.exp->type == N_INT
                && n->pow.exp->i >= 1 && n->pow.exp->i <= 1000000) {
                int d = den_degree_hint(n->pow.base, var);
                if (d < 0) return -1;
                long long v = (long long)d * n->pow.exp->i;
                return v > 1000000 ? 1000001 : (int)v;
            }
            return -1;
        case N_ADD: {
            int m = 0;
            for (int i = 0; i < n->list.n; i++) {
                int d = den_degree_hint(n->list.args[i], var);
                if (d < 0) return -1;
                if (d > m) m = d;
            }
            return m;
        }
        case N_MUL: {
            int s = 0;
            for (int i = 0; i < n->list.n; i++) {
                int d = den_degree_hint(n->list.args[i], var);
                if (d < 0) return -1;
                s += d;
                if (s > INTEGRATE_MAX_DEN_DEG) return s;
            }
            return s;
        }
        default:
            return -1;
    }
}

/* v2.4：部分分式积分，支持重因子。
   分母先 factor，再用 partial_fraction_decompose 做精确分解，
   最后逐项积分：A/(x-r) → A·log(x-r)；A/(x-r)^k → A·(x-r)^{1-k}/(1-k)。 */
static Node *try_partial_fractions(Node *expr, const char *var) {
    Node *den = node_int(1);
    Node *num = node_int(1);
    int has_den = 0;
    if (!collect_split(expr, var, &num, &den, &has_den) || !has_den)
        return NULL;

    /* 高次分母的 factor 会非常慢（x^100-1 甚至挂起）。
       这里只做语法层的次数探测，不构造多项式：poly_from_expr(x^100)
       要重复做 100 次多项式乘法，本身就是慢点。 */
    if (den_degree_hint(den, var) > INTEGRATE_MAX_DEN_DEG) {
        node_free(den);
        node_free(num);
        return NULL;
    }

    Node *den_f = factor(node_clone(den));
    den_f = simplify(den_f);
    node_free(den);
    num = simplify(num);

    PFTerm *terms;
    int n;
    if (!partial_fraction_decompose(num, den_f, var, &terms, &n)) {
        node_free(den_f);
        node_free(num);
        return NULL;
    }

    Node *result = node_int(0);
    for (int i = 0; i < n; i++) {
        if (terms[i].power == 0) {
            Node *poly_int = integrate_inner(node_clone(terms[i].coeff), var);
            if (!poly_int) {
                for (int k = 0; k < n; k++) {
                    if (terms[k].root) node_free(terms[k].root);
                    node_free(terms[k].coeff);
                }
                cleanup_free(terms);
                node_free(den_f);
                node_free(num);
                node_free(result);
                return NULL;
            }
            result = simplify(node_add(result, poly_int));
            continue;
        }
        Node *lin = node_add(node_sym(var),
                             node_neg(node_clone(terms[i].root)));
        Node *integ;
        if (terms[i].power == 1) {
            integ = node_func("log", lin);
        } else {
            long e = 1 - terms[i].power;            /* <= -1 */
            Node *pw = node_pow(lin, node_int(e));
            /* 1/e 为负：写成 -(1/|e|)·pw，避免打印器把 -1 系数显示成 "-" */
            integ = simplify(node_neg(
                node_mul(node_rat_si(1, (long)(-e)), pw)));
        }
        Node *term = node_mul(node_clone(terms[i].coeff), integ);
        result = simplify(node_add(result, term));
    }

    for (int i = 0; i < n; i++) {
        if (terms[i].root) node_free(terms[i].root);
        node_free(terms[i].coeff);
    }
    cleanup_free(terms);
    node_free(den_f);
    node_free(num);
    return result;
}


/* ===== v2.4：三角替换 / 双曲替换 =====
 *
 * 处理 C·sqrt(q)^e，e = ±1，q 为关于 var 的二次多项式。
 * 配方 q = a(u² + K2)，u = x + b/(2a)，K2 = -D/(4a²)，s = sqrt(|a|)。
 *
 *   a>0（log 型，K2 可正可负，公式统一）：
 *     ∫ du/sqrt(q) = (1/s)·log(s·u + sqrt(q))
 *     ∫ sqrt(q) du = (u/2)sqrt(q) + (s·K2/2)·log(s·u + sqrt(q))
 *   a<0 且 K2<0（圆型，q = |a|(K0²-u²)，K0 = sqrt(-K2)）：
 *     ∫ du/sqrt(q) = (1/s)·asin(u/K0)
 *     ∫ sqrt(q) du = (u/2)sqrt(q) - (s·K2/2)·asin(u/K0)
 *
 * a<0 且 K2>0 时 q 恒负（虚数），K2=0 时 q 是完全平方，都不处理。
 * 结果始终用原始 q 与 u 表达，不引入临时变量。
 */
static int is_sqrt_node(Node *n) {
    return n && n->type == N_FUNC && strcmp(n->func.name, "sqrt") == 0;
}

static int collect_sqrt_factor(Node *f, const char *var,
                               Node **q, int *e, Node **coef) {
    if (is_sqrt_node(f)) {
        if (*q && !node_same(*q, f->func.arg)) return 0;
        if (!*q) *q = node_clone(f->func.arg);
        (*e)++;
        return 1;
    }
    if (f->type == N_POW && is_sqrt_node(f->pow.base)
        && f->pow.exp->type == N_INT) {
        long long k = f->pow.exp->i;
        if (k < -8 || k > 8 || k == 0) return 0;
        if (*q && !node_same(*q, f->pow.base->func.arg)) return 0;
        if (!*q) *q = node_clone(f->pow.base->func.arg);
        *e += (int)k;
        return 1;
    }
    if (!contains_var(f, var)) {
        *coef = node_mul(*coef, node_clone(f));
        return 1;
    }
    return 0;
}

/* 匹配 C·sqrt(q)^e，成功时 q / coef 为新树（调用方释放） */
static int match_sqrt_power(Node *expr, const char *var,
                            Node **q, int *e, Node **coef) {
    *q = NULL; *e = 0;
    *coef = node_int(1);
    int ok = 1;
    if (expr->type == N_MUL) {
        for (int i = 0; i < expr->list.n && ok; i++)
            ok = collect_sqrt_factor(expr->list.args[i], var, q, e, coef);
    } else {
        ok = collect_sqrt_factor(expr, var, q, e, coef);
    }
    return ok && *q && (*e == 1 || *e == -1);
}

static Node *try_trig_substitution(Node *expr, const char *var) {
    Node *q = NULL, *coef = NULL;
    int e = 0;
    if (!match_sqrt_power(expr, var, &q, &e, &coef)) {
        if (q) node_free(q);
        node_free(coef);
        return NULL;
    }

    Rational a, b, c;
    if (!extract_quadratic_coeffs(q, var, &a, &b, &c)) {
        node_free(q); node_free(coef);
        return NULL;
    }

    /* D = b² - 4ac */
    Rational b2, four, tmp, four_ac, D;
    rat_init(b2); rat_init(four); rat_init(tmp);
    rat_init(four_ac); rat_init(D);
    rat_mul(b2, b, b);
    rat_from_int(four, 4);
    rat_mul(tmp, four, a);
    rat_mul(four_ac, tmp, c);
    rat_sub(D, b2, four_ac);

    /* two_a = 2a, b_over_2a = b/(2a) */
    Rational two_a, b_over_2a;
    rat_init(two_a); rat_init(b_over_2a);
    rat_from_int(two_a, 2);
    rat_mul(two_a, two_a, a);
    rat_div(b_over_2a, b, two_a);

    /* K2 = -D / (4a²) */
    Rational a2, four_a2, negD, K2;
    rat_init(a2); rat_init(four_a2); rat_init(negD); rat_init(K2);
    rat_mul(a2, a, a);
    rat_from_int(four_a2, 4);
    rat_mul(four_a2, four_a2, a2);
    mpq_neg(negD, D);
    rat_div(K2, negD, four_a2);

    int a_pos = mpq_sgn(a) > 0;
    int k2_zero = mpq_sgn(K2) == 0;
    /* a<0 且 K2>0 → q 恒负；K2=0 → q 为完全平方，都交给其它路径 */
    int usable = !k2_zero && (a_pos || mpq_sgn(K2) < 0);

    if (!usable) {
        rat_clear(b2); rat_clear(four); rat_clear(tmp);
        rat_clear(four_ac); rat_clear(D);
        rat_clear(two_a); rat_clear(b_over_2a);
        rat_clear(a2); rat_clear(four_a2); rat_clear(negD); rat_clear(K2);
        rat_clear(a); rat_clear(b); rat_clear(c);
        node_free(q); node_free(coef);
        return NULL;
    }

    /* |a| */
    Rational abs_a;
    rat_init(abs_a);
    rat_set(abs_a, a);
    if (mpq_sgn(abs_a) < 0) mpq_neg(abs_a, abs_a);

    Node *s = simplify(node_func("sqrt", node_rat(abs_a)));
    Node *u = simplify(node_add(node_sym(var), node_rat(b_over_2a)));
    Node *sqrt_q = node_func("sqrt", node_clone(q));
    Node *half = node_rat_si(1, 2);

    Node *F = NULL;
    if (a_pos) {
        /* L = s·u + sqrt(q) */
        Node *L = simplify(node_add(node_mul(node_clone(s), node_clone(u)),
                                    node_clone(sqrt_q)));
        Node *logL = node_func("log", L);
        Node *inv_s = node_pow(node_clone(s), node_int(-1));
        if (e == -1) {
            F = simplify(node_mul(inv_s, logL));
        } else {
            Node *t1 = node_mul(half,
                                node_mul(node_clone(u), node_clone(sqrt_q)));
            Node *c2 = simplify(node_mul(
                node_mul(node_rat_si(1, 2), node_clone(s)), node_rat(K2)));
            F = simplify(node_add(t1, node_mul(c2, logL)));
        }
    } else {
        /* K0 = sqrt(-K2)，T = u/K0 */
        Rational negK2;
        rat_init(negK2);
        mpq_neg(negK2, K2);
        Node *K0 = simplify(node_func("sqrt", node_rat(negK2)));
        rat_clear(negK2);
        Node *T = simplify(node_mul(node_clone(u),
                                    node_pow(node_clone(K0), node_int(-1))));
        Node *asinT = node_func("asin", T);
        Node *inv_s = node_pow(node_clone(s), node_int(-1));
        if (e == -1) {
            F = simplify(node_mul(inv_s, asinT));
        } else {
            Node *t1 = node_mul(half,
                                node_mul(node_clone(u), node_clone(sqrt_q)));
            Node *sK2 = node_rat(K2);
            mpq_neg(sK2->r, sK2->r);           /* -K2 = K0² > 0 */
            Node *c2 = simplify(node_mul(
                node_mul(node_rat_si(1, 2), node_clone(s)), sK2));
            F = simplify(node_add(t1, node_mul(c2, asinT)));
        }
    }

    Node *result = simplify(node_mul(coef, F));

    rat_clear(b2); rat_clear(four); rat_clear(tmp);
    rat_clear(four_ac); rat_clear(D);
    rat_clear(two_a); rat_clear(b_over_2a);
    rat_clear(a2); rat_clear(four_a2); rat_clear(negD); rat_clear(K2);
    rat_clear(abs_a);
    rat_clear(a); rat_clear(b); rat_clear(c);
    node_free(q);
    return result;
}

static Node *integrate_inner(Node *expr, const char *var) {
    if (!expr) return NULL;

    if (is_const_wrt(expr, var)) {
        Node *c = node_clone(expr);
        Node *x = node_sym(var);
        return simplify(node_mul(c, x));
    }

    if (is_var(expr, var)) {
        Node *x2 = node_pow(node_sym(var), node_int(2));
        return simplify(node_mul(node_rat_si(1, 2), x2));
    }

    /* atan 形式（优先） */
    {
        Node *at = try_arctan_form(expr, var);
        if (at) return at;
    }

    /* 三角替换：sqrt(二次式) 的倒数与本身 */
    {
        Node *ts = try_trig_substitution(expr, var);
        if (ts) return ts;
    }

    /* 部分分式 */
    {
        Node *pf = try_partial_fractions(expr, var);
        if (pf) return pf;
    }

    if (expr->type == N_POW) {
        Node *base = expr->pow.base;
        Node *exp  = expr->pow.exp;

        if (base->type == N_CONST && strcmp(base->name, "e") == 0) {
            Node *coef;
            if (extract_linear(exp, var, &coef)) {
                Node *eu = node_clone(expr);
                if (coef->type == N_INT && coef->i == 1) {
                    node_free(coef);
                    return simplify(eu);
                }
                Node *inv = node_pow(coef, node_int(-1));
                return simplify(node_mul(inv, eu));
            }
        }

        if (is_var(base, var) && exp->type == N_INT) {
            long long n = exp->i;
            if (n == -1) {
                return node_func("log", node_sym(var));
            }
            long long new_n = n + 1;
            Node *xp = node_pow(node_sym(var), node_int(new_n));
            return simplify(node_mul(node_rat_si(1, new_n), xp));
        }
    }

    if (expr->type == N_FUNC) {
        const char *f = expr->func.name;
        Node *arg = expr->func.arg;
        Node *coef;

        if (strcmp(f, "sin") == 0 && extract_linear(arg, var, &coef)) {
            Node *inner = node_clone(arg);
            Node *neg_cos = node_neg(node_func("cos", inner));
            if (coef->type == N_INT && coef->i == 1) {
                node_free(coef);
                return simplify(neg_cos);
            }
            Node *inv = node_pow(coef, node_int(-1));
            return simplify(node_mul(inv, neg_cos));
        }
        if (strcmp(f, "cos") == 0 && extract_linear(arg, var, &coef)) {
            Node *inner = node_clone(arg);
            Node *sin_u = node_func("sin", inner);
            if (coef->type == N_INT && coef->i == 1) {
                node_free(coef);
                return simplify(sin_u);
            }
            Node *inv = node_pow(coef, node_int(-1));
            return simplify(node_mul(inv, sin_u));
        }
        if (strcmp(f, "exp") == 0 && extract_linear(arg, var, &coef)) {
            Node *eu = node_clone(expr);
            if (coef->type == N_INT && coef->i == 1) {
                node_free(coef);
                return simplify(eu);
            }
            Node *inv = node_pow(coef, node_int(-1));
            return simplify(node_mul(inv, eu));
        }
    }

    if (expr->type == N_ADD) {
        Node **args = cleanup_alloc(expr->list.n * sizeof(Node *));
        for (int i = 0; i < expr->list.n; i++) {
            args[i] = integrate_inner(expr->list.args[i], var);
            if (!args[i]) {
                for (int k = 0; k < i; k++) node_free(args[k]);
                cleanup_free(args);
                return NULL;
            }
        }
        Node *r = node_alloc_raw();
        r->type = N_ADD;
        r->list.args = args;
        r->list.n = expr->list.n;
        return simplify(r);
    }

    if (expr->type == N_MUL) {
        int var_count = 0;
        int var_idx = -1;
        for (int i = 0; i < expr->list.n; i++) {
            if (!is_const_wrt(expr->list.args[i], var)) {
                var_count++;
                var_idx = i;
            }
        }
        if (var_count == 1) {
            Node *var_part = expr->list.args[var_idx];
            Node *inner = integrate_inner(node_clone(var_part), var);
            if (!inner) return NULL;

            int nc = expr->list.n - 1;
            Node **all = cleanup_alloc((nc + 1) * sizeof(Node *));
            int k = 0;
            for (int i = 0; i < expr->list.n; i++) {
                if (i != var_idx) all[k++] = node_clone(expr->list.args[i]);
            }
            all[nc] = inner;
            Node *r = node_alloc_raw();
            r->type = N_MUL;
            r->list.args = all;
            r->list.n = nc + 1;
            return simplify(r);
        }
    }

    return NULL;
}

static Node *replace_subexpr(Node *n, Node *target, Node *replacement) {
    if (!n) return NULL;
    if (node_same(n, target)) {
        return node_clone(replacement);
    }
    switch (n->type) {
        case N_INT: return node_int(n->i);
        case N_RAT: return node_rat(n->r);
        case N_REAL: return node_real(n->d);
        case N_SYM: return node_sym(n->name);
        case N_CONST: return node_const(n->name);
        case N_FUNC:
            return node_func(n->func.name,
                             replace_subexpr(n->func.arg, target, replacement));
        case N_ADD:
        case N_MUL: {
            Node **args = cleanup_alloc(n->list.n * sizeof(Node *));
            for (int i = 0; i < n->list.n; i++)
                args[i] = replace_subexpr(n->list.args[i], target, replacement);
            Node *r = node_alloc_raw();
            r->type = n->type;
            r->list.args = args;
            r->list.n = n->list.n;
            return r;
        }
        case N_POW:
            return node_pow(replace_subexpr(n->pow.base, target, replacement),
                            replace_subexpr(n->pow.exp, target, replacement));
        default:
            return node_clone(n);
    }
}

typedef struct { Node **items; int n, cap; } NodeList;

static void collect_subs(Node *n, const char *var, NodeList *list) {
    if (!n) return;
    if (!contains_var(n, var)) return;
    for (int i = 0; i < list->n; i++) {
        if (node_same(list->items[i], n)) return;
    }
    if (list->n == list->cap) {
        list->cap = list->cap ? list->cap * 2 : 16;
        Node **tmp = xrealloc(list->items, list->cap * sizeof(Node *));
        if (!tmp) error_throw("错误：内存不足");
        list->items = tmp;
    }
    list->items[list->n++] = n;
    switch (n->type) {
        case N_ADD:
        case N_MUL:
            for (int i = 0; i < n->list.n; i++)
                collect_subs(n->list.args[i], var, list);
            break;
        case N_POW:
            collect_subs(n->pow.base, var, list);
            collect_subs(n->pow.exp, var, list);
            break;
        case N_FUNC:
            collect_subs(n->func.arg, var, list);
            break;
        default:
            break;
    }
}

static Node *try_u_substitution(Node *expr, const char *var) {
    NodeList list = {0};
    collect_subs(expr, var, &list);

    char *tmpvar = make_tmpvar();

    for (int i = 0; i < list.n; i++) {
        Node *u = list.items[i];
        if (is_var(u, var)) continue;
        if (is_const_wrt(u, var)) continue;

        Node *du = diff(u, var);
        if (!du) continue;

        Node *inv = node_pow(node_clone(du), node_int(-1));
        node_free(du);
        Node *rate = simplify(node_mul(node_clone(expr), inv));

        Node *t = node_sym(tmpvar);
        Node *gt = replace_subexpr(rate, u, t);
        node_free(t);
        node_free(rate);

        if (contains_var(gt, var)) {
            node_free(gt);
            continue;
        }

        Node *Gt = integrate_inner(gt, tmpvar);
        node_free(gt);
        if (!Gt) continue;

        Node *t2 = node_sym(tmpvar);
        Node *Gu = replace_subexpr(Gt, t2, u);
        node_free(t2);
        node_free(Gt);

        cleanup_free(tmpvar);
        cleanup_free(list.items);
        return Gu;
    }

    cleanup_free(tmpvar);
    cleanup_free(list.items);
    return NULL;
}

static int liate_priority(Node *n) {
    if (n->type == N_FUNC) {
        const char *f = n->func.name;
        if (strcmp(f, "log") == 0 || strcmp(f, "ln") == 0) return 100;
        if (strcmp(f, "asin") == 0 || strcmp(f, "acos") == 0
            || strcmp(f, "atan") == 0) return 90;
        if (strcmp(f, "sin") == 0 || strcmp(f, "cos") == 0
            || strcmp(f, "tan") == 0) return 70;
        if (strcmp(f, "exp") == 0) return 60;
        return 50;
    }
    if (n->type == N_POW) {
        if (n->pow.base->type == N_CONST
            && strcmp(n->pow.base->name, "e") == 0) return 60;
        if (n->pow.base->type == N_SYM) return 80;
        return 50;
    }
    if (n->type == N_SYM) return 80;
    return 0;
}

static Node *try_parts(Node *expr, const char *var);

/* 表达式规模保护：分部积分递归会把表达式越滚越大，
   高次分母（如 1/(x^100-1)）会让 simplify 长时间不返回。
   超过阈值即放弃，交给顶层明确报「不支持的积分形式」。 */
static long count_nodes(Node *n, long cap) {
    if (!n) return 0;
    long c = 1;
    switch (n->type) {
        case N_FUNC: c += count_nodes(n->func.arg, cap); break;
        case N_POW:  c += count_nodes(n->pow.base, cap)
                        + count_nodes(n->pow.exp, cap); break;
        case N_EQ:   c += count_nodes(n->eq.lhs, cap)
                        + count_nodes(n->eq.rhs, cap); break;
        case N_ADD: case N_MUL: case N_VECTOR: case N_MATRIX:
            for (int i = 0; i < n->list.n; i++) {
                c += count_nodes(n->list.args[i], cap);
                if (c > cap) return c;
            }
            break;
        case N_CALL:
            for (int i = 0; i < n->call.n; i++) {
                c += count_nodes(n->call.args[i], cap);
                if (c > cap) return c;
            }
            break;
        default: break;
    }
    return c > cap ? cap + 1 : c;
}

static Node *try_all(Node *expr, const char *var) {
    if (count_nodes(expr, INTEGRATE_MAX_NODES) > INTEGRATE_MAX_NODES)
        return NULL;
    if (++g_integrate_depth > INTEGRATE_MAX_DEPTH) {
        g_integrate_depth--;
        error_throw("错误：积分递归深度超限");
    }

    Node *r = integrate_inner(expr, var);
    if (!r) r = try_u_substitution(expr, var);
    if (!r) r = try_parts(expr, var);

    g_integrate_depth--;
    return r;
}

static Node *try_parts(Node *expr, const char *var) {
    Node *u;
    Node *dv;

    if (expr->type == N_MUL) {
        int n = expr->list.n;
        if (n < 2) return NULL;
        int u_idx = -1;
        int best = -1;
        for (int i = 0; i < n; i++) {
            Node *f = expr->list.args[i];
            int p = liate_priority(f);
            if (p > best) { best = p; u_idx = i; }
        }
        if (u_idx < 0 || best < 50) return NULL;
        u = expr->list.args[u_idx];
        if (n == 2) {
            dv = node_clone(expr->list.args[1 - u_idx]);
        } else {
            Node **rest = cleanup_alloc((n - 1) * sizeof(Node *));
            int k = 0;
            for (int i = 0; i < n; i++)
                if (i != u_idx) rest[k++] = node_clone(expr->list.args[i]);
            dv = node_alloc_raw();
            dv->type = N_MUL;
            dv->list.args = rest;
            dv->list.n = n - 1;
        }
    } else {
        if (liate_priority(expr) < 50) return NULL;
        u = expr;
        dv = node_int(1);
    }

    dv = simplify(dv);

    Node *v = integrate_inner(dv, var);
    node_free(dv);
    if (!v) return NULL;

    Node *du = diff(u, var);
    if (!du) { node_free(v); return NULL; }

    Node *v_du = simplify(node_mul(node_clone(v), du));
    Node *rec = try_all(v_du, var);
    node_free(v_du);
    if (!rec) { node_free(v); return NULL; }

    Node *uv = simplify(node_mul(node_clone(u), node_clone(v)));
    Node *neg_rec = node_neg(rec);
    Node *result = simplify(node_add(uv, neg_rec));

    node_free(v);
    return result;
}

/* 顶层快速拒答：形如 1/(x-r)^k 且 k 超过重数上限时，
   部分分式会失败，u-替换 / 分部积分递归又会把表达式越滚越大直到挂起。
   直接给明确错误，比让用户等一个超时强。 */
static int over_multiplicity(Node *expr, const char *var) {
    if (!expr) return 0;
    if (expr->type == N_MUL) {
        for (int i = 0; i < expr->list.n; i++)
            if (over_multiplicity(expr->list.args[i], var)) return 1;
        return 0;
    }
    if (expr->type == N_POW
        && expr->pow.exp->type == N_INT
        && expr->pow.exp->i < 0
        && expr->pow.exp->i >= -32
        && -expr->pow.exp->i > INTEGRATE_MAX_MULT
        && den_degree_hint(expr->pow.base, var) == 1)
        return 1;
    return 0;
}

Node *integrate(Node *expr, const char *var) {
    g_integrate_depth = 0;
    if (over_multiplicity(expr, var))
        error_throw("错误：部分分式重因子重数上限 %d", INTEGRATE_MAX_MULT);
    Node *r = try_all(expr, var);
    if (r) return r;

    error_throw("错误：不支持的积分形式");
    return NULL;
}