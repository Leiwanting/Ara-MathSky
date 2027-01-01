/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* diff.c - 求导 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "diff.h"
#include "simplify.h"
#include "error.h"

#include "cleanup.h"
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
        case N_EQ:
        case N_CALL:
        case N_FUNC_DEF:
        case N_VECTOR:
        case N_MATRIX:
            return 0;
    }
    return 0;
}

static Node *diff_func_outer(Node *n) {
    const char *f = n->func.name;
    Node *u = n->func.arg;

    if (strcmp(f, "sin") == 0)
        return node_func("cos", node_clone(u));
    if (strcmp(f, "cos") == 0)
        return node_neg(node_func("sin", node_clone(u)));
    if (strcmp(f, "tan") == 0) {
        Node *c = node_func("cos", node_clone(u));
        Node *c2 = node_pow(c, node_int(2));
        return node_pow(c2, node_int(-1));
    }

    if (strcmp(f, "asin") == 0) {
        Node *u2 = node_pow(node_clone(u), node_int(2));
        Node *one_minus = node_add(node_int(1), node_neg(u2));
        Node *s = node_func("sqrt", one_minus);
        return node_pow(s, node_int(-1));
    }
    if (strcmp(f, "acos") == 0) {
        Node *u2 = node_pow(node_clone(u), node_int(2));
        Node *one_minus = node_add(node_int(1), node_neg(u2));
        Node *s = node_func("sqrt", one_minus);
        return node_neg(node_pow(s, node_int(-1)));
    }
    if (strcmp(f, "atan") == 0) {
        Node *u2 = node_pow(node_clone(u), node_int(2));
        Node *one_plus = node_add(node_int(1), u2);
        return node_pow(one_plus, node_int(-1));
    }

    if (strcmp(f, "sinh") == 0)
        return node_func("cosh", node_clone(u));
    if (strcmp(f, "cosh") == 0)
        return node_func("sinh", node_clone(u));
    if (strcmp(f, "tanh") == 0) {
        Node *c = node_func("cosh", node_clone(u));
        Node *c2 = node_pow(c, node_int(2));
        return node_pow(c2, node_int(-1));
    }

    if (strcmp(f, "exp") == 0)
        return node_func("exp", node_clone(u));
    if (strcmp(f, "log") == 0 || strcmp(f, "ln") == 0)
        return node_pow(node_clone(u), node_int(-1));

    if (strcmp(f, "sqrt") == 0) {
        Node *s = node_func("sqrt", node_clone(u));
        Node *two_s = node_mul(node_int(2), s);
        return node_pow(two_s, node_int(-1));
    }
    if (strcmp(f, "abs") == 0)
        return node_func("sign", node_clone(u));

    error_throw("错误：未知函数的导数 '%s'", f);
    return NULL;
}

Node *diff(Node *expr, const char *var) {
    if (!expr) return NULL;

    if (is_const_wrt(expr, var)) {
        return node_int(0);
    }

    switch (expr->type) {
        case N_SYM:
            return node_int(1);

        case N_ADD: {
            Node **args = cleanup_alloc(expr->list.n * sizeof(Node *));
            for (int i = 0; i < expr->list.n; i++)
                args[i] = diff(expr->list.args[i], var);
            Node *r = node_alloc_raw();
            r->type = N_ADD;
            r->list.args = args;
            r->list.n = expr->list.n;
            return simplify(r);
        }

        case N_MUL: {
            int n = expr->list.n;
            Node **terms = cleanup_alloc(n * sizeof(Node *));
            for (int i = 0; i < n; i++) {
                Node **factors = cleanup_alloc(n * sizeof(Node *));
                for (int j = 0; j < n; j++) {
                    if (j == i)
                        factors[j] = diff(expr->list.args[j], var);
                    else
                        factors[j] = node_clone(expr->list.args[j]);
                }
                Node *term = node_alloc_raw();
                term->type = N_MUL;
                term->list.args = factors;
                term->list.n = n;
                terms[i] = term;
            }
            Node *sum = node_alloc_raw();
            sum->type = N_ADD;
            sum->list.args = terms;
            sum->list.n = n;
            return simplify(sum);
        }

        case N_POW: {
            Node *base = expr->pow.base;
            Node *exp  = expr->pow.exp;

            if (is_const_wrt(exp, var)) {
                Node *n_clone = node_clone(exp);
                Node *exp_minus_1 = simplify(node_add(node_clone(exp), node_int(-1)));
                Node *pow_part = node_pow(node_clone(base), exp_minus_1);
                Node *base_deriv = diff(base, var);
                Node **args = cleanup_alloc(3 * sizeof(Node *));
                args[0] = n_clone;
                args[1] = pow_part;
                args[2] = base_deriv;
                Node *r = node_alloc_raw();
                r->type = N_MUL;
                r->list.args = args;
                r->list.n = 3;
                return simplify(r);
            }

            if (is_const_wrt(base, var)) {
                Node *pow_part = node_pow(node_clone(base), node_clone(exp));
                Node *ln_part = node_func("log", node_clone(base));
                Node *exp_deriv = diff(exp, var);
                Node **args = cleanup_alloc(3 * sizeof(Node *));
                args[0] = pow_part;
                args[1] = ln_part;
                args[2] = exp_deriv;
                Node *r = node_alloc_raw();
                r->type = N_MUL;
                r->list.args = args;
                r->list.n = 3;
                return simplify(r);
            }

            Node *f = base;
            Node *g = exp;
            Node *fp = diff(f, var);
            Node *gp = diff(g, var);

            Node *lnf = node_func("log", node_clone(f));
            Node *term1 = node_mul(gp, lnf);

            Node *fp_over_f = node_mul(fp, node_pow(node_clone(f), node_int(-1)));
            Node *term2 = node_mul(node_clone(g), fp_over_f);

            Node *inner = node_add(term1, term2);
            Node *fg = node_pow(node_clone(f), node_clone(g));
            Node *result = node_mul(fg, inner);
            return simplify(result);
        }

        case N_FUNC: {
            Node *outer = diff_func_outer(expr);
            Node *inner_deriv = diff(expr->func.arg, var);
            Node *r = node_mul(outer, inner_deriv);
            return simplify(r);
        }

        case N_EQ:
            error_throw("错误：不能对等式求导（等式左侧为变量时才是赋值）");
            return NULL;
        case N_CALL:
            error_throw("错误：不能对用户函数调用求导（请先展开函数体）");
            return NULL;
        case N_FUNC_DEF:
            error_throw("错误：不能对函数定义求导");
            return NULL;
        case N_VECTOR:
            error_throw("错误：不能对向量求导");
            return NULL;
        case N_MATRIX:
            error_throw("错误：不能对矩阵求导");
            return NULL;
        case N_INT:
        case N_RAT:
        case N_REAL:
        case N_CONST:
            return node_int(0);
    }
    error_throw("错误：无法对该表达式求导");
    return NULL;
}