/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* series.c - 泰勒级数展开
 *
 *   f(x) ≈ Σ_{n=0}^{order} f^(n)(a) / n! * (x - a)^n
 *
 * point 是数字（0、1、1/2 之类），order 是正整数。
 * 反复求导、代入、除阶乘、累加。
 */
#include <stdlib.h>
#include <string.h>
#include "series.h"
#include "diff.h"
#include "simplify.h"
#include "error.h"

#include "cleanup.h"
/* 把表达式里的 var 换成 val（新树） */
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
        case N_ADD: case N_MUL: case N_VECTOR: case N_MATRIX: {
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

Node *series(Node *expr, const char *var, Rational point, int order) {
    if (order < 0)
        error_throw("错误：series 的阶数必须非负");

    /* 展开点节点 a（从 Rational 构造） */
    Node *a;
    if (rat_is_int(point) && mpz_fits_slong_p(mpq_numref(point))) {
        a = node_int(mpz_get_si(mpq_numref(point)));
    } else {
        a = node_rat(point);
    }

    /* 累加器 */
    Node *acc = node_int(0);

    /* 当前导数 f^(n)，初始 f^(0) = expr */
    Node *cur = node_clone(expr);

    /* 阶乘 n! 用 GMP 有理数累乘，long long 在 21! 就溢出了 */
    Rational fact;
    rat_init(fact);
    rat_from_int(fact, 1);

    for (int n = 0; n <= order; n++) {
        /* 代入 x = a */
        Node *val = subst_var(cur, var, a);
        val = simplify(val);

        /* 如果 val 为 0，这一项跳过 */
        int is_zero = (val->type == N_INT && val->i == 0);
        if (!is_zero) {
            /* term = val / n! * (x - a)^n */
            Node *term;
            if (n == 0) {
                term = node_clone(val);
            } else {
                /* (x - a)^n */
                Node *xma = node_add(node_sym(var),
                                     node_neg(node_clone(a)));
                Node *pw = node_pow(xma, node_int(n));

                /* val / n! * (x-a)^n */
                Node *denom = node_rat(fact);
                Node *inv = node_pow(denom, node_int(-1));
                term = node_mul(node_clone(val), node_mul(inv, pw));
            }
            acc = simplify(node_add(acc, term));
        }
        node_free(val);

        /* 准备下一项：求导，更新阶乘 */
        if (n < order) {
            Node *d = diff(cur, var);
            node_free(cur);
            cur = d;
            Rational mul;
            rat_init(mul);
            rat_from_int(mul, n + 1);
            rat_mul(fact, fact, mul);
            rat_clear(mul);
        }
    }

    rat_clear(fact);
    node_free(cur);
    node_free(a);

    return simplify(acc);
}