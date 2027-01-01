/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* main.c - 入口：解析 → 代入 → 化简 → 打印 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <errno.h>
#include <limits.h>
#include <mpfr.h>
#include "node.h"
#include "number.h"
#include "lexer.h"
#include "parser.h"
#include "simplify.h"
#include "print.h"
#include "env.h"
#include "function.h"
#include "diff.h"
#include "integrate.h"
#include "implicit.h"
#include "param.h"
#include "expand.h"
#include "factor.h"
#include "poly.h"
#include "partial.h"
#include "det.h"
#include "rref.h"
#include "linear.h"
#include "series.h"
#include "solve.h"
#include "sum.h"
#include "limit.h"
#include "trig.h"
#include "error.h"

#include "cleanup.h"
#define VERSION_STRING "Ara-MathSky 1.0.1 衡"

#define MAX_INPUT_LEN     65536
#define SUM_MAX_ITER      100000ULL
#define MAX_POW_EXP       1000000L
#define SERIES_MAX_ORDER  64
#define IDENTITY_MAX_N    256
#define EVAL_MAX_DIGITS   100000
#define MAX_CALL_DEPTH    64

static FuncTable *g_funcs = NULL;
static char **g_params = NULL;
static int g_nparams = 0;
static mpfr_prec_t g_mpfr_prec = 256;
static int g_eval_digits = 15;
static int g_call_depth = 0;

static int is_param(const char *name) {
    for (int i = 0; i < g_nparams; i++)
        if (strcmp(name, g_params[i]) == 0) return 1;
    return 0;
}

static int has_symbol(Node *n) {
    if (!n) return 0;
    switch (n->type) {
        case N_SYM: return 1;
        case N_INT: case N_RAT: case N_REAL: return 0;
        case N_CONST: return 1;
        case N_FUNC: return 1;
        case N_ADD: case N_MUL: case N_VECTOR: case N_MATRIX:
            for (int i = 0; i < n->list.n; i++)
                if (has_symbol(n->list.args[i])) return 1;
            return 0;
        case N_POW:
            return has_symbol(n->pow.base) || has_symbol(n->pow.exp);
        case N_EQ:
            return has_symbol(n->eq.lhs) || has_symbol(n->eq.rhs);
        case N_CALL:
            for (int i = 0; i < n->call.n; i++)
                if (has_symbol(n->call.args[i])) return 1;
            return 0;
        case N_FUNC_DEF:
            return has_symbol(n->funcdef.body);
    }
    return 0;
}

static int contains_i(Node *n) {
    if (!n) return 0;
    switch (n->type) {
        case N_CONST: return strcmp(n->name, "i") == 0;
        case N_INT: case N_RAT: case N_REAL: case N_SYM: return 0;
        case N_FUNC: return contains_i(n->func.arg);
        case N_ADD: case N_MUL: case N_VECTOR: case N_MATRIX:
            for (int i = 0; i < n->list.n; i++)
                if (contains_i(n->list.args[i])) return 1;
            return 0;
        case N_POW:
            return contains_i(n->pow.base) || contains_i(n->pow.exp);
        case N_EQ:
            return contains_i(n->eq.lhs) || contains_i(n->eq.rhs);
        case N_CALL:
            for (int i = 0; i < n->call.n; i++)
                if (contains_i(n->call.args[i])) return 1;
            return 0;
        case N_FUNC_DEF:
            return contains_i(n->funcdef.body);
    }
    return 0;
}

static int has_vector_or_matrix(Node *n) {
    if (!n) return 0;
    switch (n->type) {
        case N_VECTOR: case N_MATRIX: return 1;
        case N_INT: case N_RAT: case N_REAL: case N_SYM: case N_CONST: return 0;
        case N_FUNC: return has_vector_or_matrix(n->func.arg);
        case N_ADD: case N_MUL: {
            for (int i = 0; i < n->list.n; i++)
                if (has_vector_or_matrix(n->list.args[i])) return 1;
            return 0;
        }
        case N_POW:
            return has_vector_or_matrix(n->pow.base)
                || has_vector_or_matrix(n->pow.exp);
        case N_EQ:
            return has_vector_or_matrix(n->eq.lhs)
                || has_vector_or_matrix(n->eq.rhs);
        case N_CALL: {
            for (int i = 0; i < n->call.n; i++)
                if (has_vector_or_matrix(n->call.args[i])) return 1;
            return 0;
        }
        case N_FUNC_DEF:
            return has_vector_or_matrix(n->funcdef.body);
    }
    return 0;
}

static int contains_var(Node *n, const char *name) {
    if (!n) return 0;
    switch (n->type) {
        case N_SYM: return strcmp(n->name, name) == 0;
        case N_INT: case N_RAT: case N_REAL: case N_CONST: return 0;
        case N_FUNC: return contains_var(n->func.arg, name);
        case N_ADD: case N_MUL: case N_VECTOR: case N_MATRIX:
            for (int i = 0; i < n->list.n; i++)
                if (contains_var(n->list.args[i], name)) return 1;
            return 0;
        case N_POW:
            return contains_var(n->pow.base, name)
                || contains_var(n->pow.exp, name);
        case N_EQ:
            return contains_var(n->eq.lhs, name)
                || contains_var(n->eq.rhs, name);
        case N_CALL:
            for (int i = 0; i < n->call.n; i++)
                if (contains_var(n->call.args[i], name)) return 1;
            return 0;
        case N_FUNC_DEF:
            return 0;
    }
    return 0;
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

static void eval(Node *n, Rational out) {
    switch (n->type) {
        case N_INT: rat_from_int(out, n->i); return;
        case N_RAT: rat_set(out, n->r); return;
        case N_ADD: {
            rat_from_int(out, 0);
            Rational tmp;
            rat_init(tmp);
            for (int i = 0; i < n->list.n; i++) {
                eval(n->list.args[i], tmp);
                rat_add(out, out, tmp);
            }
            rat_clear(tmp);
            return;
        }
        case N_MUL: {
            rat_from_int(out, 1);
            Rational tmp;
            rat_init(tmp);
            for (int i = 0; i < n->list.n; i++) {
                eval(n->list.args[i], tmp);
                rat_mul(out, out, tmp);
            }
            rat_clear(tmp);
            return;
        }
        case N_POW: {
            Rational b, e;
            rat_init(b); rat_init(e);
            eval(n->pow.base, b);
            eval(n->pow.exp, e);
            if (!rat_is_int(e)) {
                rat_clear(b); rat_clear(e);
                error_throw("错误：指数不是整数");
            }
            if (!mpz_fits_slong_p(mpq_numref(e))) {
                rat_clear(b); rat_clear(e);
                error_throw("错误：指数过大");
            }
            long ev = mpz_get_si(mpq_numref(e));
            rat_pow(out, b, ev);
            rat_clear(b); rat_clear(e);
            return;
        }
        default:
            error_throw("错误：无法求值");
    }
}

static void eval_to_mpfr_c(Node *n, mpfr_t re, mpfr_t im);

static void eval_to_mpfr_real(Node *n, mpfr_t re, mpfr_t im) {
    mpfr_set_zero(im, 1);
    switch (n->type) {
        case N_INT:
            mpfr_set_si(re, n->i, MPFR_RNDN);
            break;
        case N_RAT:
            /* 之前先经 mpq_get_d 压成 double，50 位精度从第 17 位起全是垃圾 */
            mpfr_set_q(re, n->r, MPFR_RNDN);
            break;
        case N_REAL:
            mpfr_set_d(re, n->d, MPFR_RNDN);
            break;
        case N_CONST:
            if (strcmp(n->name, "pi") == 0) {
                mpfr_const_pi(re, MPFR_RNDN);
            } else if (strcmp(n->name, "e") == 0) {
                mpfr_set_ui(re, 1, MPFR_RNDN);
                mpfr_exp(re, re, MPFR_RNDN);
            } else if (strcmp(n->name, "i") == 0) {
                mpfr_set_zero(re, 1);
                mpfr_set_ui(im, 1, MPFR_RNDN);
            } else {
                error_throw("错误：未知常量 '%s'", n->name);
            }
            break;
        default:
            error_throw("错误：无法数值求值");
    }
}

static void eval_to_mpfr_c(Node *n, mpfr_t re, mpfr_t im) {
    switch (n->type) {
        case N_INT:
        case N_RAT:
        case N_REAL:
        case N_CONST:
            eval_to_mpfr_real(n, re, im);
            return;
        case N_SYM:
            error_throw("错误：符号 '%s' 未赋值", n->name);
            return;
        case N_ADD: {
            mpfr_t tr, ti;
            MPFR_INIT2(tr, g_mpfr_prec);
            MPFR_INIT2(ti, g_mpfr_prec);
            mpfr_set_zero(re, 1);
            mpfr_set_zero(im, 1);
            for (int i = 0; i < n->list.n; i++) {
                eval_to_mpfr_c(n->list.args[i], tr, ti);
                mpfr_add(re, re, tr, MPFR_RNDN);
                mpfr_add(im, im, ti, MPFR_RNDN);
            }
            MPFR_CLEAR(tr); MPFR_CLEAR(ti);
            return;
        }
        case N_MUL: {
            mpfr_t acc_re, acc_im, tr, ti;
            MPFR_INIT2(acc_re, g_mpfr_prec);
            MPFR_INIT2(acc_im, g_mpfr_prec);
            MPFR_INIT2(tr, g_mpfr_prec);
            MPFR_INIT2(ti, g_mpfr_prec);
            mpfr_set_ui(acc_re, 1, MPFR_RNDN);
            mpfr_set_zero(acc_im, 1);
            for (int i = 0; i < n->list.n; i++) {
                eval_to_mpfr_c(n->list.args[i], tr, ti);
                mpfr_t p1, p2, p3, p4, nr, ni;
                MPFR_INIT2(p1, g_mpfr_prec);
                MPFR_INIT2(p2, g_mpfr_prec);
                MPFR_INIT2(p3, g_mpfr_prec);
                MPFR_INIT2(p4, g_mpfr_prec);
                MPFR_INIT2(nr, g_mpfr_prec);
                MPFR_INIT2(ni, g_mpfr_prec);
                mpfr_mul(p1, acc_re, tr, MPFR_RNDN);
                mpfr_mul(p2, acc_im, ti, MPFR_RNDN);
                mpfr_mul(p3, acc_re, ti, MPFR_RNDN);
                mpfr_mul(p4, acc_im, tr, MPFR_RNDN);
                mpfr_sub(nr, p1, p2, MPFR_RNDN);
                mpfr_add(ni, p3, p4, MPFR_RNDN);
                mpfr_set(acc_re, nr, MPFR_RNDN);
                mpfr_set(acc_im, ni, MPFR_RNDN);
                MPFR_CLEAR(p1); MPFR_CLEAR(p2); MPFR_CLEAR(p3); MPFR_CLEAR(p4);
                MPFR_CLEAR(nr); MPFR_CLEAR(ni);
            }
            mpfr_set(re, acc_re, MPFR_RNDN);
            mpfr_set(im, acc_im, MPFR_RNDN);
            MPFR_CLEAR(acc_re); MPFR_CLEAR(acc_im);
            MPFR_CLEAR(tr); MPFR_CLEAR(ti);
            return;
        }
        case N_POW: {
            mpfr_t br, bi, er, ei;
            MPFR_INIT2(br, g_mpfr_prec);
            MPFR_INIT2(bi, g_mpfr_prec);
            MPFR_INIT2(er, g_mpfr_prec);
            MPFR_INIT2(ei, g_mpfr_prec);
            eval_to_mpfr_c(n->pow.base, br, bi);
            eval_to_mpfr_c(n->pow.exp, er, ei);
            if (!mpfr_zero_p(ei) || !mpfr_integer_p(er)) {
                error_throw("错误：复数的指数必须是整数（暂不支持非整数指数）");
            }
            if (mpfr_cmp_si(er, MAX_POW_EXP) > 0 ||
                mpfr_cmp_si(er, -MAX_POW_EXP) < 0)
                error_throw("错误：指数过大（上限 %ld）", MAX_POW_EXP);
            long ev = mpfr_get_si(er, MPFR_RNDN);
            if (ev == 0) {
                mpfr_set_ui(re, 1, MPFR_RNDN);
                mpfr_set_zero(im, 1);
            } else {
                mpfr_t acc_re, acc_im;
                MPFR_INIT2(acc_re, g_mpfr_prec);
                MPFR_INIT2(acc_im, g_mpfr_prec);
                mpfr_set(acc_re, br, MPFR_RNDN);
                mpfr_set(acc_im, bi, MPFR_RNDN);
                for (long k = 1; k < (ev < 0 ? -ev : ev); k++) {
                    mpfr_t p1, p2, p3, p4, nr, ni;
                    MPFR_INIT2(p1, g_mpfr_prec);
                    MPFR_INIT2(p2, g_mpfr_prec);
                    MPFR_INIT2(p3, g_mpfr_prec);
                    MPFR_INIT2(p4, g_mpfr_prec);
                    MPFR_INIT2(nr, g_mpfr_prec);
                    MPFR_INIT2(ni, g_mpfr_prec);
                    mpfr_mul(p1, acc_re, br, MPFR_RNDN);
                    mpfr_mul(p2, acc_im, bi, MPFR_RNDN);
                    mpfr_mul(p3, acc_re, bi, MPFR_RNDN);
                    mpfr_mul(p4, acc_im, br, MPFR_RNDN);
                    mpfr_sub(nr, p1, p2, MPFR_RNDN);
                    mpfr_add(ni, p3, p4, MPFR_RNDN);
                    mpfr_set(acc_re, nr, MPFR_RNDN);
                    mpfr_set(acc_im, ni, MPFR_RNDN);
                    MPFR_CLEAR(p1); MPFR_CLEAR(p2); MPFR_CLEAR(p3); MPFR_CLEAR(p4);
                    MPFR_CLEAR(nr); MPFR_CLEAR(ni);
                }
                if (ev < 0) {
                    mpfr_t denom, nr, ni, t;
                    MPFR_INIT2(denom, g_mpfr_prec);
                    MPFR_INIT2(nr, g_mpfr_prec);
                    MPFR_INIT2(ni, g_mpfr_prec);
                    MPFR_INIT2(t, g_mpfr_prec);
                    mpfr_mul(denom, acc_re, acc_re, MPFR_RNDN);
                    mpfr_mul(t, acc_im, acc_im, MPFR_RNDN);
                    mpfr_add(denom, denom, t, MPFR_RNDN);
                    MPFR_CLEAR(t);
                    mpfr_div(nr, acc_re, denom, MPFR_RNDN);
                    mpfr_neg(ni, acc_im, MPFR_RNDN);
                    mpfr_div(ni, ni, denom, MPFR_RNDN);
                    mpfr_set(re, nr, MPFR_RNDN);
                    mpfr_set(im, ni, MPFR_RNDN);
                    MPFR_CLEAR(denom); MPFR_CLEAR(nr); MPFR_CLEAR(ni);
                } else {
                    mpfr_set(re, acc_re, MPFR_RNDN);
                    mpfr_set(im, acc_im, MPFR_RNDN);
                }
                MPFR_CLEAR(acc_re); MPFR_CLEAR(acc_im);
            }
            MPFR_CLEAR(br); MPFR_CLEAR(bi); MPFR_CLEAR(er); MPFR_CLEAR(ei);
            return;
        }
        case N_FUNC: {
            const char *f = n->func.name;
            mpfr_t ar, ai;
            MPFR_INIT2(ar, g_mpfr_prec);
            MPFR_INIT2(ai, g_mpfr_prec);
            eval_to_mpfr_c(n->func.arg, ar, ai);

            if (!mpfr_zero_p(ai)) {
                MPFR_CLEAR(ar); MPFR_CLEAR(ai);
                error_throw("错误：函数 '%s' 的复数参数暂不支持", f);
            }

            if (strcmp(f, "sin") == 0) mpfr_sin(re, ar, MPFR_RNDN);
            else if (strcmp(f, "cos") == 0) mpfr_cos(re, ar, MPFR_RNDN);
            else if (strcmp(f, "tan") == 0) mpfr_tan(re, ar, MPFR_RNDN);
            else if (strcmp(f, "asin") == 0) {
                if (mpfr_cmp_si(ar, -1) < 0 || mpfr_cmp_si(ar, 1) > 0) {
                    MPFR_CLEAR(ar); MPFR_CLEAR(ai);
                    error_throw("错误：asin 的定义域是 [-1, 1]");
                }
                mpfr_asin(re, ar, MPFR_RNDN);
            }
            else if (strcmp(f, "acos") == 0) {
                if (mpfr_cmp_si(ar, -1) < 0 || mpfr_cmp_si(ar, 1) > 0) {
                    MPFR_CLEAR(ar); MPFR_CLEAR(ai);
                    error_throw("错误：acos 的定义域是 [-1, 1]");
                }
                mpfr_acos(re, ar, MPFR_RNDN);
            }
            else if (strcmp(f, "atan") == 0) mpfr_atan(re, ar, MPFR_RNDN);
            else if (strcmp(f, "sinh") == 0) mpfr_sinh(re, ar, MPFR_RNDN);
            else if (strcmp(f, "cosh") == 0) mpfr_cosh(re, ar, MPFR_RNDN);
            else if (strcmp(f, "tanh") == 0) mpfr_tanh(re, ar, MPFR_RNDN);
            else if (strcmp(f, "sqrt") == 0) {
                if (mpfr_sgn(ar) < 0) {
                    mpfr_neg(ar, ar, MPFR_RNDN);
                    mpfr_sqrt(im, ar, MPFR_RNDN);
                    mpfr_set_zero(re, 1);
                } else {
                    mpfr_sqrt(re, ar, MPFR_RNDN);
                    mpfr_set_zero(im, 1);
                }
            }
            else if (strcmp(f, "exp") == 0) mpfr_exp(re, ar, MPFR_RNDN);
            else if (strcmp(f, "log") == 0 || strcmp(f, "ln") == 0) {
                if (mpfr_sgn(ar) <= 0) {
                    MPFR_CLEAR(ar); MPFR_CLEAR(ai);
                    error_throw("错误：log 的定义域是正数");
                }
                mpfr_log(re, ar, MPFR_RNDN);
            }
            else if (strcmp(f, "abs") == 0) mpfr_abs(re, ar, MPFR_RNDN);
            else if (strcmp(f, "sign") == 0) {
                int s = mpfr_sgn(ar);
                mpfr_set_si(re, s > 0 ? 1 : (s < 0 ? -1 : 0), MPFR_RNDN);
            }
            else {
                MPFR_CLEAR(ar); MPFR_CLEAR(ai);
                error_throw("错误：未知函数 '%s'", f);
            }
            if (strcmp(f, "sqrt") != 0) mpfr_set_zero(im, 1);
            MPFR_CLEAR(ar); MPFR_CLEAR(ai);
            return;
        }
        default:
            error_throw("错误：无法数值求值");
    }
}

static Node *expand_calls(Node *n, Env *env);

static Node *expand_calls(Node *n, Env *env) {
    if (!n) return NULL;
    switch (n->type) {
        case N_INT: return node_int(n->i);
        case N_RAT: return node_rat(n->r);
        case N_REAL: return node_real(n->d);
        case N_CONST: return node_const(n->name);
        case N_SYM: {
            if (is_param(n->name)) return node_sym(n->name);
            Node *v = env_get(env, n->name);
            if (v) return env_subst(env, v);
            return node_sym(n->name);
        }
        case N_FUNC:
            return node_func(n->func.name, expand_calls(n->func.arg, env));
        case N_ADD: case N_MUL: case N_VECTOR: case N_MATRIX: {
            Node **args = cleanup_alloc(n->list.n * sizeof(Node *));
            for (int i = 0; i < n->list.n; i++)
                args[i] = expand_calls(n->list.args[i], env);
            Node *r = node_alloc_raw();
            r->type = n->type;
            r->list.args = args;
            r->list.n = n->list.n;
            return r;
        }
        case N_POW:
            return node_pow(expand_calls(n->pow.base, env),
                            expand_calls(n->pow.exp, env));
        case N_EQ:
            return node_eq(expand_calls(n->eq.lhs, env),
                           expand_calls(n->eq.rhs, env));
        case N_CALL: {
            if (++g_call_depth > MAX_CALL_DEPTH)
                error_throw("错误：用户函数调用递归过深（上限 %d）", MAX_CALL_DEPTH);
            Function *f = functable_get(g_funcs, n->call.fname);
            if (!f) error_throw("错误：未定义的函数 '%s'", n->call.fname);
            if (f->nparams != n->call.n)
                error_throw("错误：函数 '%s' 需要 %d 个参数，给了 %d 个",
                            f->name, f->nparams, n->call.n);
            Env *local = env_new();
            for (int i = 0; i < f->nparams; i++) {
                Node *val = expand_calls(n->call.args[i], env);
                env_set(local, f->params[i], val);
            }
            Node *result = expand_calls(f->body, local);
            env_free(local);
            g_call_depth--;
            return result;
        }
        case N_FUNC_DEF:
            return NULL;
    }
    return NULL;
}

static Node *expand_calls_no_env(Node *n) {
    Env *empty = env_new();
    Node *r = expand_calls(n, empty);
    env_free(empty);
    return r;
}

static int eval_double(Node *n, double *out, const char *var, double x) {
    switch (n->type) {
        case N_INT: *out = (double)n->i; return 1;
        case N_RAT: *out = mpq_get_d(n->r); return 1;
        case N_REAL: *out = n->d; return 1;
        case N_CONST:
            if (strcmp(n->name, "pi") == 0) { *out = M_PI; return 1; }
            if (strcmp(n->name, "e") == 0)  { *out = M_E;  return 1; }
            return 0;
        case N_SYM:
            if (strcmp(n->name, var) == 0) { *out = x; return 1; }
            return 0;
        case N_FUNC: {
            double arg;
            if (!eval_double(n->func.arg, &arg, var, x)) return 0;
            const char *f = n->func.name;
            if (strcmp(f, "sin") == 0) *out = sin(arg);
            else if (strcmp(f, "cos") == 0) *out = cos(arg);
            else if (strcmp(f, "tan") == 0) *out = tan(arg);
            else if (strcmp(f, "exp") == 0) *out = exp(arg);
            else if (strcmp(f, "log") == 0 || strcmp(f, "ln") == 0) {
                if (arg <= 0) return 0;
                *out = log(arg);
            }
            else if (strcmp(f, "sqrt") == 0) {
                if (arg < 0) return 0;
                *out = sqrt(arg);
            }
            else if (strcmp(f, "abs") == 0) *out = fabs(arg);
            else return 0;
            return 1;
        }
        case N_ADD: {
            double s = 0;
            for (int i = 0; i < n->list.n; i++) {
                double v;
                if (!eval_double(n->list.args[i], &v, var, x)) return 0;
                s += v;
            }
            *out = s;
            return 1;
        }
        case N_MUL: {
            double p = 1;
            for (int i = 0; i < n->list.n; i++) {
                double v;
                if (!eval_double(n->list.args[i], &v, var, x)) return 0;
                p *= v;
            }
            *out = p;
            return 1;
        }
        case N_POW: {
            double b, e;
            if (!eval_double(n->pow.base, &b, var, x)) return 0;
            if (!eval_double(n->pow.exp, &e, var, x)) return 0;
            if (b < 0 && e != floor(e)) return 0;
            *out = pow(b, e);
            return 1;
        }
        default: return 0;
    }
}

typedef Node *(*UnaryNodeFn)(Node *);

static void run_unary_node_op(Node *root, const char *name, UnaryNodeFn f) {
    if (root->call.n != 1)
        error_throw("错误：%s 需要 1 个参数", name);
    Node *arg = expand_calls_no_env(root->call.args[0]);
    Node *r = f(arg);
    print_expr(r);
    node_free(arg);
    node_free(r);
    node_free(root);
}

static void run_sum_product(Node *root) {
    const char *op = root->call.fname;
    if (root->call.n != 4)
        error_throw("错误：%s 需要 4 个参数：expr、var、low、high", op);

    Node *expr = root->call.args[0];
    Node *var_node = root->call.args[1];
    if (var_node->type != N_SYM)
        error_throw("错误：%s 的第二个参数必须是变量", op);

    Node *low = simplify(expand_calls_no_env(root->call.args[2]));
    Node *high = simplify(expand_calls_no_env(root->call.args[3]));

    if (low->type != N_INT || high->type != N_INT) {
        node_free(low); node_free(high);
        error_throw("错误：%s 的上下限必须是整数", op);
    }

    long long lo = low->i;
    long long hi = high->i;
    node_free(low);
    node_free(high);

    const char *var = var_node->name;

    if (hi < lo) {
        Node *empty = strcmp(op, "sum") == 0 ? node_int(0) : node_int(1);
        print_expr(empty);
        node_free(empty);
        node_free(root);
        return;
    }

    /* 用无符号差值：原来 hi-lo 既差一，又会在极端上下限上溢出 */
    unsigned long long iters =
        (unsigned long long)hi - (unsigned long long)lo + 1ULL;
    if (iters > SUM_MAX_ITER) {
        error_throw("错误：%s 的迭代次数过多（上限 %llu）", op,
                    (unsigned long long)SUM_MAX_ITER);
    }

    /* v2.2：能拿闭式就不逐项迭代 */
    if (strcmp(op, "sum") == 0) {
        Node *closed = sum_closed_form(expr, var, lo, hi);
        if (closed) {
            print_expr(closed);
            node_free(closed);
            node_free(root);
            return;
        }
    }

    int is_sum = strcmp(op, "sum") == 0;
    Node *acc = is_sum ? node_int(0) : node_int(1);
    for (long long k = lo; k <= hi; k++) {
        Node *kv = node_int(k);
        Node *subst = subst_var(expr, var, kv);
        node_free(kv);              /* 原来每次迭代漏一个 node_int */
        Node *t = simplify(subst);
        acc = simplify(is_sum ? node_add(acc, t) : node_mul(acc, t));
    }
    print_expr(acc);
    node_free(acc);
    node_free(root);
}

int try_numeric_limit(Node *expr, const char *var,
                              int target_kind, double target_val,
                              double *out) {
    double prev = 0;
    int have_prev = 0;
    int stable_count = 0;

    for (int k = 1; k <= 25; k++) {
        double x;
        if (target_kind == 0) {
            x = target_val + pow(10.0, -k);
        } else if (target_kind == 1) {
            x = pow(10.0, k);
        } else {
            x = -pow(10.0, k);
        }

        double val;
        int ok = eval_double(expr, &val, var, x);
        if (!ok && target_kind == 0) {
            x = target_val - pow(10.0, -k);
            ok = eval_double(expr, &val, var, x);
        }
        if (!ok) return 0;
        if (!isfinite(val)) return 0;

        if (fabs(val) < 1e-10) {
            stable_count++;
            if (stable_count >= 3) {
                *out = 0;
                return 1;
            }
        } else if (have_prev && fabs(val - prev) < 1e-12) {
            *out = val;
            return 1;
        } else {
            stable_count = 0;
        }

        prev = val;
        have_prev = 1;
    }
    return 0;
}

static void run_limit(Node *root) {
    if (root->call.n != 3)
        error_throw("错误：limit 需要 3 个参数：expr、var、target");

    Node *expr = expand_calls_no_env(root->call.args[0]);
    expr = simplify(expr);
    Node *var_node = root->call.args[1];
    Node *target = root->call.args[2];

    if (var_node->type != N_SYM) {
        node_free(expr);
        error_throw("错误：limit 的第二个参数必须是变量");
    }

    const char *var = var_node->name;

    int target_kind = 0;
    double target_val = 0;

    if (target->type == N_SYM && strcmp(target->name, "inf") == 0) {
        target_kind = 1;
    } else if (target->type == N_MUL
               && target->list.n == 2
               && target->list.args[0]->type == N_INT
               && target->list.args[0]->i == -1
               && target->list.args[1]->type == N_SYM
               && strcmp(target->list.args[1]->name, "inf") == 0) {
        target_kind = -1;
    } else if (target->type == N_INT) {
        target_kind = 0;
        target_val = (double)target->i;
    } else if (target->type == N_RAT) {
        target_kind = 0;
        target_val = mpq_get_d(target->r);
    } else if (target->type == N_REAL) {
        target_kind = 0;
        target_val = target->d;
    } else {
        node_free(expr);
        error_throw("错误：limit 的第三个参数必须是数字、inf 或 -inf");
    }

    /* v2.3：先走符号求解（代入 / L'Hôpital / 无穷远次数比较），
       得到的是精确表达式；判不出来才降级到数值逼近，并明确标注。 */
    simplify_reset_steps();
    Node *sym = limit_symbolic(expr, var, target_kind,
                               target_kind == 0 ? target : NULL);
    if (sym) {
        print_expr(sym);
        node_free(sym);
    } else {
        double result;
        if (try_numeric_limit(expr, var, target_kind, target_val, &result)) {
            printf("（数值近似）%.10g\n", result);
        } else {
            printf("（极限未能符号判定，数值逼近也未收敛）\n");
        }
    }
    node_free(expr);
    node_free(root);
}

/* v2.7：simplify(expr) —— 把化简器暴露成用户可调用函数。
 * 走 expand_calls_no_env 展开用户自定义函数，再 simplify 一轮，
 * 与 limit/diff 等入口的处理保持一致。 */
static void run_simplify(Node *root) {
    if (root->call.n != 1)
        error_throw("错误：simplify 需要 1 个参数：表达式");

    Node *expr = expand_calls_no_env(root->call.args[0]);
    simplify_reset_steps();
    Node *result = simplify(expr);

    print_expr(result);

    node_free(result);
    node_free(root);
}

static void run_series(Node *root) {
    if (root->call.n != 4)
        error_throw("错误：series 需要 4 个参数：expr、var、point、order");

    Node *expr = expand_calls_no_env(root->call.args[0]);
    expr = simplify(expr);
    Node *var_node = root->call.args[1];
    Node *point_node = root->call.args[2];
    Node *order_node = root->call.args[3];

    if (var_node->type != N_SYM) {
        node_free(expr);
        error_throw("错误：series 的第二个参数必须是变量");
    }

    Rational point;
    rat_init(point);
    if (point_node->type == N_INT) {
        rat_from_int(point, point_node->i);
    } else if (point_node->type == N_RAT) {
        rat_set(point, point_node->r);
    } else {
        rat_clear(point);
        node_free(expr);
        error_throw("错误：series 的展开点必须是数字");
    }

    Node *ord = simplify(expand_calls_no_env(order_node));
    if (ord->type != N_INT || ord->i < 0 || ord->i > SERIES_MAX_ORDER) {
        node_free(ord);
        rat_clear(point);
        node_free(expr);
        error_throw("错误：series 的阶数必须是 0..%d 的整数", SERIES_MAX_ORDER);
    }
    int order = (int)ord->i;
    node_free(ord);

    const char *var = var_node->name;

    Node *result = series(expr, var, point, order);
    print_expr(result);

    rat_clear(point);
    node_free(expr);
    node_free(result);
    node_free(root);
}

static void run_vector_op(Node *root) {
    const char *op = root->call.fname;

    if (strcmp(op, "dot") == 0) {
        if (root->call.n != 2)
            error_throw("错误：dot 需要 2 个向量");
        Node *a = expand_calls_no_env(root->call.args[0]);
        Node *b = expand_calls_no_env(root->call.args[1]);
        if (a->type != N_VECTOR || b->type != N_VECTOR) {
            node_free(a); node_free(b);
            error_throw("错误：dot 的参数必须是向量");
        }
        if (a->list.n != b->list.n) {
            node_free(a); node_free(b);
            error_throw("错误：dot 的两个向量长度不匹配");
        }
        Node **terms = cleanup_alloc(a->list.n * sizeof(Node *));
        for (int i = 0; i < a->list.n; i++)
            terms[i] = node_mul(node_clone(a->list.args[i]),
                                node_clone(b->list.args[i]));
        Node *sum = node_alloc_raw();
        sum->type = N_ADD;
        sum->list.args = terms;
        sum->list.n = a->list.n;
        Node *r = simplify(sum);
        print_expr(r);
        node_free(a); node_free(b); node_free(r); node_free(root);
        return;
    }

    if (strcmp(op, "norm") == 0) {
        if (root->call.n != 1)
            error_throw("错误：norm 需要 1 个向量");
        Node *a = expand_calls_no_env(root->call.args[0]);
        if (a->type != N_VECTOR) {
            node_free(a);
            error_throw("错误：norm 的参数必须是向量");
        }
        Node **terms = cleanup_alloc(a->list.n * sizeof(Node *));
        for (int i = 0; i < a->list.n; i++)
            terms[i] = node_pow(node_clone(a->list.args[i]), node_int(2));
        Node *sum = node_alloc_raw();
        sum->type = N_ADD;
        sum->list.args = terms;
        sum->list.n = a->list.n;
        Node *sum_s = simplify(sum);
        Node *r = simplify(node_func("sqrt", sum_s));
        print_expr(r);
        node_free(a); node_free(r); node_free(root);
        return;
    }

    if (strcmp(op, "cross") == 0) {
        if (root->call.n != 2)
            error_throw("错误：cross 需要 2 个向量");
        Node *a = expand_calls_no_env(root->call.args[0]);
        Node *b = expand_calls_no_env(root->call.args[1]);
        if (a->type != N_VECTOR || b->type != N_VECTOR
            || a->list.n != 3 || b->list.n != 3) {
            node_free(a); node_free(b);
            error_throw("错误：cross 需要两个 3 维向量");
        }
        Node *a0 = a->list.args[0], *a1 = a->list.args[1], *a2 = a->list.args[2];
        Node *b0 = b->list.args[0], *b1 = b->list.args[1], *b2 = b->list.args[2];
        Node *c0 = simplify(node_add(
            node_mul(node_clone(a1), node_clone(b2)),
            node_neg(node_mul(node_clone(a2), node_clone(b1)))));
        Node *c1 = simplify(node_add(
            node_mul(node_clone(a2), node_clone(b0)),
            node_neg(node_mul(node_clone(a0), node_clone(b2)))));
        Node *c2 = simplify(node_add(
            node_mul(node_clone(a0), node_clone(b1)),
            node_neg(node_mul(node_clone(a1), node_clone(b0)))));
        Node **elems = cleanup_alloc(3 * sizeof(Node *));
        elems[0] = c0; elems[1] = c1; elems[2] = c2;
        Node *r = node_vector(elems, 3);
        Node *rs = simplify(r);
        print_expr(rs);
        node_free(a); node_free(b); node_free(rs); node_free(root);
        return;
    }

    if (strcmp(op, "transpose") == 0) {
        if (root->call.n != 1)
            error_throw("错误：transpose 需要 1 个矩阵");
        Node *m = expand_calls_no_env(root->call.args[0]);
        if (m->type != N_MATRIX) {
            node_free(m);
            error_throw("错误：transpose 的参数必须是矩阵");
        }
        int rows = m->list.n;
        int cols = m->list.args[0]->list.n;
        Node **newrows = cleanup_alloc(cols * sizeof(Node *));
        for (int j = 0; j < cols; j++) {
            Node **elems = cleanup_alloc(rows * sizeof(Node *));
            for (int i = 0; i < rows; i++)
                elems[i] = simplify(
                    node_clone(m->list.args[i]->list.args[j]));
            newrows[j] = node_vector(elems, rows);
        }
        Node *r = node_matrix(newrows, cols);
        print_expr(r);
        node_free(m); node_free(r); node_free(root);
        return;
    }

    if (strcmp(op, "identity") == 0) {
        if (root->call.n != 1)
            error_throw("错误：identity 需要 1 个整数");
        Node *arg = root->call.args[0];
        if (arg->type != N_INT || arg->i <= 0 || arg->i > IDENTITY_MAX_N)
            error_throw("错误：identity 的参数必须是 1..%d 的整数", IDENTITY_MAX_N);
        int n = (int)arg->i;
        Node **rows = cleanup_alloc(n * sizeof(Node *));
        for (int i = 0; i < n; i++) {
            Node **elems = cleanup_alloc(n * sizeof(Node *));
            for (int j = 0; j < n; j++)
                elems[j] = node_int(i == j ? 1 : 0);
            rows[i] = node_vector(elems, n);
        }
        Node *r = node_matrix(rows, n);
        print_expr(r);
        node_free(r); node_free(root);
        return;
    }

    if (strcmp(op, "mat_pow") == 0) {
        if (root->call.n != 2)
            error_throw("错误：mat_pow 需要 2 个参数：矩阵、指数");
        Node *m = expand_calls_no_env(root->call.args[0]);
        Node *e = expand_calls_no_env(root->call.args[1]);
        e = simplify(e);
        if (e->type != N_INT) {
            node_free(e); node_free(m); node_free(root);
            error_throw("错误：mat_pow 的第二个参数必须是整数");
        }
        Node *r = mat_pow(m, e->i);
        print_expr(r);
        node_free(e);
        node_free(m);
        node_free(r);
        node_free(root);
        return;
    }

    if (strcmp(op, "inverse") == 0) {
        run_unary_node_op(root, "inverse", inverse);
        return;
    }
    if (strcmp(op, "trace") == 0) {
        run_unary_node_op(root, "trace", trace);
        return;
    }
    if (strcmp(op, "rank") == 0) {
        run_unary_node_op(root, "rank", rank);
        return;
    }
    if (strcmp(op, "nullspace") == 0) {
        run_unary_node_op(root, "nullspace", nullspace);
        return;
    }
    if (strcmp(op, "diag") == 0) {
        run_unary_node_op(root, "diag", diag);
        return;
    }
}

static void run_verify(Env *env, Node *root) {
    if (root->call.n != 2)
        error_throw("错误：verify 需要 2 个参数");

    Node *a = env_subst(env, root->call.args[0]);
    Node *tmp = expand_calls(a, env);
    node_free(a); a = tmp;
    tmp = expand(a);
    node_free(a); a = simplify(tmp);

    Node *b = env_subst(env, root->call.args[1]);
    tmp = expand_calls(b, env);
    node_free(b); b = tmp;
    tmp = expand(b);
    node_free(b); b = simplify(tmp);

    Node *neg_b = node_neg(b);
    Node *diff_expr = simplify(node_add(a, neg_b));

    int eq = (diff_expr->type == N_INT && diff_expr->i == 0);
    printf("%s\n", eq ? "true" : "false");

    node_free(diff_expr);
    node_free(root);
}

/* LaTeX 模式专用：solve 结果去重 + 标重数 */
static void print_solve_result_latex(Node *result) {
    if (!result || result->type != N_VECTOR) {
        print_expr(result);
        return;
    }
    int n = result->list.n;
    int *used = cleanup_calloc(n, sizeof(int));
    for (int i = 0; i < n; i++) {
        if (used[i]) continue;
        int count = 1;
        for (int j = i + 1; j < n; j++) {
            if (!used[j] && node_same(result->list.args[i],
                                      result->list.args[j])) {
                used[j] = 1;
                count++;
            }
        }
        used[i] = 1;

        char *s = expr_to_str(result->list.args[i]);
        if (count > 1)
            printf("%s \\quad (m = %d)\n", s, count);
        else
            printf("%s\n", s);
        cleanup_free(s);
    }
    cleanup_free(used);
}

/* 单解是 [x = .., y = ..]；多解是 [[x = .., y = ..], [...]] */
static void print_solution_set(Node *result) {
    if (!result) return;
    int nested = result->type == N_VECTOR && result->list.n > 0
                 && result->list.args[0]->type == N_VECTOR;
    if (print_get_mode() == PRINT_LATEX) {
        if (nested) {
            for (int i = 0; i < result->list.n; i++)
                print_solve_result_latex(result->list.args[i]);
        } else {
            print_solve_result_latex(result);
        }
        return;
    }
    if (nested) {
        for (int i = 0; i < result->list.n; i++) {
            Node *sol = result->list.args[i];
            printf("解 %d:\n", i + 1);
            if (sol->type == N_VECTOR)
                for (int j = 0; j < sol->list.n; j++)
                    print_expr(sol->list.args[j]);
            else
                print_expr(sol);
        }
    } else if (result->type == N_VECTOR) {
        for (int i = 0; i < result->list.n; i++)
            print_expr(result->list.args[i]);
    } else {
        print_expr(result);
    }
}

static void run_inner(Env *env, const char *src) {
    simplify_reset_steps();

    /* 空输入 / 纯注释行直接跳过，命令行与 REPL 行为一致 */
    const char *p = src;
    while (*p == ' ' || *p == '\t' || *p == '\r') p++;
    if (*p == '\0' || *p == '#') return;

    TokenList *tl = lex(src);
    if (!tl) return;
    Node *root = parse(tl);
    tokenlist_free(tl);
    if (!root) return;

    if (root->type == N_CALL &&
        (strcmp(root->call.fname, "dot") == 0
         || strcmp(root->call.fname, "norm") == 0
         || strcmp(root->call.fname, "cross") == 0
         || strcmp(root->call.fname, "transpose") == 0
         || strcmp(root->call.fname, "identity") == 0
         || strcmp(root->call.fname, "inverse") == 0
         || strcmp(root->call.fname, "trace") == 0
         || strcmp(root->call.fname, "rank") == 0
         || strcmp(root->call.fname, "nullspace") == 0
         || strcmp(root->call.fname, "mat_pow") == 0
         || strcmp(root->call.fname, "diag") == 0)) {
        run_vector_op(root);
        return;
    }

    if (root->type == N_CALL && strcmp(root->call.fname, "sum") == 0) {
        run_sum_product(root);
        return;
    }
    if (root->type == N_CALL && strcmp(root->call.fname, "product") == 0) {
        run_sum_product(root);
        return;
    }
    if (root->type == N_CALL && strcmp(root->call.fname, "limit") == 0) {
        run_limit(root);
        return;
    }
    if (root->type == N_CALL && strcmp(root->call.fname, "simplify") == 0) {
        run_simplify(root);
        return;
    }
    if (root->type == N_CALL && strcmp(root->call.fname, "series") == 0) {
        run_series(root);
        return;
    }

    if (root->type == N_CALL && strcmp(root->call.fname, "solve") == 0) {
        if (root->call.n != 2)
            error_throw("错误：solve 需要 2 个参数：方程、变量");
        Node *eq = root->call.args[0];
        Node *vn = root->call.args[1];

        if (eq->type == N_VECTOR && vn->type == N_VECTOR) {
            Node *eqs_e = expand_calls_no_env(eq);
            Node *result = solve_system(eqs_e, vn);
            node_free(eqs_e);
            print_solution_set(result);
            node_free(result);
            node_free(root);
            return;
        }

        if (eq->type != N_EQ)
            error_throw("错误：solve 的第一个参数必须是方程");
        if (vn->type != N_SYM)
            error_throw("错误：solve 的第二个参数必须是变量");
        Node *eq_e = expand_calls_no_env(eq);
        char *var = cleanup_strdup(vn->name);
        Node *result = solve(eq_e, var);
        node_free(eq_e);
        if (print_get_mode() == PRINT_LATEX)
            print_solve_result_latex(result);
        else if (result->type == N_VECTOR) {
            for (int i = 0; i < result->list.n; i++)
                print_expr(result->list.args[i]);
        } else {
            print_expr(result);
        }
        cleanup_free(var);
        node_free(result);
        node_free(root);
        return;
    }

    if (root->type == N_CALL && strcmp(root->call.fname, "eigenvalues") == 0) {
        if (root->call.n != 1)
            error_throw("错误：eigenvalues 需要 1 个矩阵");
        Node *m = expand_calls_no_env(root->call.args[0]);
        Node *m_s = simplify(m);
        Node *result = eigenvalues(m_s);
        if (print_get_mode() == PRINT_LATEX)
            print_solve_result_latex(result);
        else if (result->type == N_VECTOR) {
            for (int i = 0; i < result->list.n; i++)
                print_expr(result->list.args[i]);
        } else {
            print_expr(result);
        }
        node_free(m_s);
        node_free(result);
        node_free(root);
        return;
    }

    if (root->type == N_CALL && strcmp(root->call.fname, "det") == 0) {
        run_unary_node_op(root, "det", det);
        return;
    }

    if (root->type == N_CALL && strcmp(root->call.fname, "rref") == 0) {
        run_unary_node_op(root, "rref", rref);
        return;
    }

    if (root->type == N_CALL && strcmp(root->call.fname, "solve_linear") == 0) {
        if (root->call.n != 2)
            error_throw("错误：solve_linear 需要 2 个参数：矩阵 A、向量或矩阵 B");
        Node *A = expand_calls_no_env(root->call.args[0]);
        Node *b = expand_calls_no_env(root->call.args[1]);
        Node *r = solve_linear(A, b);
        print_expr(r);
        node_free(A);
        node_free(b);
        node_free(r);
        node_free(root);
        return;
    }

    if (root->type == N_EQ && root->eq.lhs->type == N_SYM) {
        const char *name = root->eq.lhs->name;
        Node *rhs = root->eq.rhs;
        if (contains_var(rhs, name))
            error_throw("错误：变量 '%s' 的赋值表达式中引用了自己", name);
        Node *rhs_subst = env_subst(env, rhs);
        Node *tmp = expand_calls(rhs_subst, env);
        node_free(rhs_subst);
        rhs_subst = simplify(tmp);
        env_set(env, name, rhs_subst);
        node_detach_tree(rhs_subst);
        print_expr(root);
        node_free(root);
        return;
    }

    if (root->type == N_FUNC_DEF) {
        char **save_p = g_params;
        int save_n = g_nparams;
        g_params = root->funcdef.params;
        g_nparams = root->funcdef.nparams;

        Node *expanded_body = expand_calls(root->funcdef.body, env);

        g_params = save_p;
        g_nparams = save_n;

        expanded_body = simplify(expanded_body);

        Node display;
        display.type = N_FUNC_DEF;
        display.funcdef.name = root->funcdef.name;
        display.funcdef.nparams = root->funcdef.nparams;
        display.funcdef.params = root->funcdef.params;
        display.funcdef.body = expanded_body;
        print_expr(&display);

        functable_set(g_funcs, root->funcdef.name,
                      root->funcdef.params, root->funcdef.nparams,
                      expanded_body);
        node_detach_tree(expanded_body);
        /* 名字与参数表会被函数表长期持有，必须脱离本轮回收 */
        cleanup_detach_ptr(root->funcdef.name);
        cleanup_detach_ptr(root->funcdef.params);
        for (int i = 0; i < root->funcdef.nparams; i++)
            cleanup_detach_ptr(root->funcdef.params[i]);

        cleanup_free(root->funcdef.name);
        node_free(root->funcdef.body);
        node_unregister(root);
        cleanup_free(root);
        return;
    }

    if (root->type == N_CALL && strcmp(root->call.fname, "eval") == 0) {
        if (root->call.n < 1 || root->call.n > 2)
            error_throw("错误：eval 需要 1 或 2 个参数");

        int digits = g_eval_digits;
        if (root->call.n == 2) {
            Node *d = root->call.args[1];
            if (d->type != N_INT)
                error_throw("错误：eval 的第二个参数必须是整数");
            if (d->i < 1 || d->i > EVAL_MAX_DIGITS)
                error_throw("错误：eval 精度必须是 1..%d 位", EVAL_MAX_DIGITS);
            digits = (int)d->i;
        }

        g_mpfr_prec = (mpfr_prec_t)(digits * 3.321928094887362) + 64;

        Node *arg = env_subst(env, root->call.args[0]);
        Node *tmp = expand_calls(arg, env);
        node_free(arg); arg = tmp;
        arg = simplify(arg);

        mpfr_t re, im;
        MPFR_INIT2(re, g_mpfr_prec);
        MPFR_INIT2(im, g_mpfr_prec);
        eval_to_mpfr_c(arg, re, im);

        char fmt_re[64], fmt_im[64];
        snprintf(fmt_re, sizeof(fmt_re), "%%.%dRg", digits);
        snprintf(fmt_im, sizeof(fmt_im), "%%.%dRg", digits);

        if (mpfr_zero_p(im)) {
            mpfr_printf(fmt_re, re);
            printf("\n");
        } else {
            int need_re = !mpfr_zero_p(re);
            if (need_re) {
                mpfr_printf(fmt_re, re);
                if (mpfr_sgn(im) > 0) printf(" + ");
                else { printf(" - "); mpfr_neg(im, im, MPFR_RNDN); }
            } else if (mpfr_sgn(im) < 0) {
                printf("-");
                mpfr_neg(im, im, MPFR_RNDN);
            }
            if (mpfr_cmp_ui(im, 1) == 0) printf("i\n");
            else { mpfr_printf(fmt_im, im); printf("i\n"); }
        }

        MPFR_CLEAR(re);
        MPFR_CLEAR(im);
        node_free(arg);
        node_free(root);
        return;
    }

    if (root->type == N_CALL && strcmp(root->call.fname, "verify") == 0) {
        run_verify(env, root);
        return;
    }

    if (root->type == N_CALL && strcmp(root->call.fname, "trigexpand") == 0) {
        run_unary_node_op(root, "trigexpand", trig_expand);
        return;
    }
    if (root->type == N_CALL && strcmp(root->call.fname, "trigreduce") == 0) {
        run_unary_node_op(root, "trigreduce", trig_reduce);
        return;
    }

    if (root->type == N_CALL && strcmp(root->call.fname, "expand") == 0) {
        if (root->call.n != 1)
            error_throw("错误：expand 需要 1 个参数");
        Node *arg = expand_calls_no_env(root->call.args[0]);
        Node *result = expand(arg);
        result = simplify(result);
        print_expr(result);
        node_free(arg);
        node_free(result);
        node_free(root);
        return;
    }

    if (root->type == N_CALL && strcmp(root->call.fname, "factor") == 0) {
        if (root->call.n != 1)
            error_throw("错误：factor 需要 1 个参数");
        Node *arg = expand_calls_no_env(root->call.args[0]);
        Node *result = factor(arg);
        print_expr(result);
        node_free(arg);
        node_free(result);
        node_free(root);
        return;
    }

    if (root->type == N_CALL && strcmp(root->call.fname, "gcd") == 0) {
        if (root->call.n != 3)
            error_throw("错误：gcd 需要 3 个参数：多项式1、多项式2、变量");
        Node *p1 = root->call.args[0];
        Node *p2 = root->call.args[1];
        Node *vn = root->call.args[2];
        if (vn->type != N_SYM)
            error_throw("错误：gcd 的第三个参数必须是变量");
        Node *e1 = expand_calls_no_env(p1);
        Node *e2 = expand_calls_no_env(p2);
        char *var = cleanup_strdup(vn->name);
        Poly *P1 = poly_from_expr(e1, var);
        Poly *P2 = poly_from_expr(e2, var);
        Poly *G = poly_gcd(P1, P2);
        Node *r = poly_to_expr(G, var);
        Node *rs = simplify(r);
        print_expr(rs);
        poly_free(P1); poly_free(P2); poly_free(G);
        cleanup_free(var);
        node_free(e1); node_free(e2); node_free(rs); node_free(root);
        return;
    }

    if (root->type == N_CALL && strcmp(root->call.fname, "poly_div") == 0) {
        if (root->call.n != 3)
            error_throw("错误：poly_div 需要 3 个参数：被除式、除式、变量");
        Node *p1 = root->call.args[0];
        Node *p2 = root->call.args[1];
        Node *vn = root->call.args[2];
        if (vn->type != N_SYM)
            error_throw("错误：poly_div 的第三个参数必须是变量");
        Node *e1 = expand_calls_no_env(p1);
        Node *e2 = expand_calls_no_env(p2);
        char *var = cleanup_strdup(vn->name);
        Poly *P1 = poly_from_expr(e1, var);
        Poly *P2 = poly_from_expr(e2, var);
        Poly *rem;
        Poly *Q = poly_div(P1, P2, &rem);
        Node *q_expr = simplify(poly_to_expr(Q, var));
        Node *r_expr = simplify(poly_to_expr(rem, var));
        printf("商：");
        print_expr(q_expr);
        printf("余：");
        print_expr(r_expr);
        poly_free(P1); poly_free(P2); poly_free(Q); poly_free(rem);
        cleanup_free(var);
        node_free(e1); node_free(e2);
        node_free(q_expr); node_free(r_expr);
        node_free(root);
        return;
    }

    if (root->type == N_CALL && strcmp(root->call.fname, "partial_fraction") == 0) {
        if (root->call.n != 3)
            error_throw("错误：partial_fraction 需要 3 个参数：P、Q、变量");
        Node *P = root->call.args[0];
        Node *Q = root->call.args[1];
        Node *vn = root->call.args[2];
        if (vn->type != N_SYM)
            error_throw("错误：partial_fraction 的第三个参数必须是变量");
        Node *Pe = expand_calls_no_env(P);
        Node *Qe = expand_calls_no_env(Q);
        Pe = simplify(Pe);
        Qe = simplify(Qe);
        char *var = cleanup_strdup(vn->name);
        Node *result = partial_fraction(Pe, Qe, var);
        print_expr(result);
        cleanup_free(var);
        node_free(Pe); node_free(Qe); node_free(result);
        node_free(root);
        return;
    }

    if (root->type == N_CALL && strcmp(root->call.fname, "diff") == 0) {
        if (root->call.n < 2)
            error_throw("错误：diff 需要至少 2 个参数");
        Node *expr = root->call.args[0];
        for (int i = 1; i < root->call.n; i++) {
            if (root->call.args[i]->type != N_SYM)
                error_throw("错误：diff 的变量参数必须是符号");
        }
        Node *e = expand_calls_no_env(expr);
        e = simplify(e);
        for (int i = 1; i < root->call.n; i++) {
            char *var = cleanup_strdup(root->call.args[i]->name);
            Node *d = diff(e, var);
            cleanup_free(var);
            node_free(e);
            e = d;
        }
        print_expr(e);
        node_free(e);
        node_free(root);
        return;
    }

    if (root->type == N_CALL && strcmp(root->call.fname, "diff_implicit") == 0) {
        if (root->call.n != 3)
            error_throw("错误：diff_implicit 需要 3 个参数：F、y 变量、x 变量");
        Node *F = root->call.args[0];
        Node *y_node = root->call.args[1];
        Node *x_node = root->call.args[2];
        if (y_node->type != N_SYM || x_node->type != N_SYM)
            error_throw("错误：diff_implicit 的变量参数必须是符号");
        Node *F_expr;
        if (F->type == N_EQ) {
            F_expr = node_add(node_clone(F->eq.lhs),
                              node_neg(node_clone(F->eq.rhs)));
        } else {
            F_expr = node_clone(F);
        }
        Env *empty = env_new();
        Node *subst = expand_calls(F_expr, empty);
        env_free(empty);
        subst = simplify(subst);
        char *yvar = cleanup_strdup(y_node->name);
        char *xvar = cleanup_strdup(x_node->name);
        Node *result = diff_implicit(subst, yvar, xvar);
        print_expr(result);
        cleanup_free(yvar); cleanup_free(xvar);
        node_free(F_expr); node_free(subst); node_free(result);
        node_free(root);
        return;
    }

    if (root->type == N_CALL && strcmp(root->call.fname, "diff_param") == 0) {
        if (root->call.n != 3)
            error_throw("错误：diff_param 需要 3 个参数：x(t)、y(t)、参数变量");
        Node *xexpr = root->call.args[0];
        Node *yexpr = root->call.args[1];
        Node *t_node = root->call.args[2];
        if (t_node->type != N_SYM)
            error_throw("错误：diff_param 的第三个参数必须是符号");
        char *tvar = cleanup_strdup(t_node->name);
        Node *xe = expand_calls_no_env(xexpr);
        xe = simplify(xe);
        Node *ye = expand_calls_no_env(yexpr);
        ye = simplify(ye);
        Node *result = diff_param(xe, ye, tvar);
        print_expr(result);
        cleanup_free(tvar);
        node_free(xe); node_free(ye); node_free(result);
        node_free(root);
        return;
    }

    if (root->type == N_CALL && strcmp(root->call.fname, "integrate") == 0) {
        if (root->call.n != 2)
            error_throw("错误：integrate 需要 2 个参数");
        Node *expr = root->call.args[0];
        Node *var_node = root->call.args[1];
        if (var_node->type != N_SYM)
            error_throw("错误：integrate 的第二个参数必须是变量");
        char *var = cleanup_strdup(var_node->name);
        Node *e = expand_calls_no_env(expr);
        e = simplify(e);
        Node *r = integrate(e, var);
        print_expr(r);
        cleanup_free(var);
        node_free(e); node_free(r);
        node_free(root);
        return;
    }

    Node *subst = env_subst(env, root);
    node_free(root);
    Node *expanded = expand_calls(subst, env);
    node_free(subst);

    int input_has_symbol = has_symbol(expanded);
    int has_i = contains_i(expanded);
    expanded = simplify(expanded);
    if (has_i) {
        expanded = expand(expanded);
        expanded = simplify(expanded);
    }

    if (input_has_symbol || has_symbol(expanded) || has_vector_or_matrix(expanded)) {
        print_expr(expanded);
    } else {
        Rational r;
        rat_init(r);
        eval(expanded, r);
        Node *res_node;
        if (rat_is_int(r) && mpz_fits_slong_p(mpq_numref(r))) {
            res_node = node_int(mpz_get_si(mpq_numref(r)));
        } else {
            res_node = node_rat(r);
        }
        rat_clear(r);
        if (print_get_mode() == PRINT_LATEX) {
            print_expr(res_node);
        } else {
            printf("= ");
            print_expr(res_node);
        }
        node_free(res_node);
    }
    node_free(expanded);
}

/* 一轮 = 一次 setjmp 保护 + 一次兜底回收。
 * longjmp 之后 run_inner 栈上的局部指针全部失效，但节点和临时数值都
 * 已登记在 cleanup 模块里，cleanup_round() 能完整释放。 */
static void run(Env *env, const char *src) {
    g_call_depth = 0;
    g_error_silent = 0;
    if (setjmp(g_error_jmp) == 0) {
        g_error_active = 1;
        run_inner(env, src);
        g_error_active = 0;
    } else {
        g_error_active = 0;
    }
    cleanup_round();
}

static void print_usage(const char *prog) {
    printf("用法：%s [选项] [表达式]\n", prog);
    printf("\n");
    printf("选项：\n");
    printf("  --latex              使用 LaTeX 输出模式\n");
    printf("  --precision N        设置 eval 默认精度（1..%d 位，默认 15）\n",
           EVAL_MAX_DIGITS);
    printf("  --version            显示版本号\n");
    printf("  --help               显示本帮助\n");
    printf("\n");
    printf("无参数时进入 REPL。REPL 命令：\n");
    printf("  :latex               切换到 LaTeX 输出模式\n");
    printf("  :normal              切换回普通输出模式\n");
    printf("  exit                 退出\n");
}

int main(int argc, char **argv) {
    g_funcs = functable_new();

    int argi = 1;
    while (argi < argc) {
        const char *a = argv[argi];
        if (strcmp(a, "--latex") == 0) {
            print_set_mode(PRINT_LATEX);
            argi++;
        } else if (strcmp(a, "--version") == 0) {
            printf("%s\n", VERSION_STRING);
            functable_free(g_funcs);
            return 0;
        } else if (strcmp(a, "--help") == 0) {
            print_usage(argv[0]);
            functable_free(g_funcs);
            return 0;
        } else if (strcmp(a, "--precision") == 0) {
            if (argi + 1 >= argc) {
                fprintf(stderr, "错误：--precision 需要参数\n");
                functable_free(g_funcs);
                return 1;
            }
            char *endp;
            errno = 0;
            long v = strtol(argv[argi + 1], &endp, 10);
            if (errno == ERANGE || *endp != '\0' || v < 1 || v > EVAL_MAX_DIGITS) {
                fprintf(stderr, "错误：--precision 需要一个 1..%d 的整数\n",
                        EVAL_MAX_DIGITS);
                functable_free(g_funcs);
                return 1;
            }
            g_eval_digits = (int)v;
            argi += 2;
        } else {
            break;
        }
    }

    if (argi < argc) {
        Env *env = env_new();
        run(env, argv[argi]);
        env_free(env);
        functable_free(g_funcs);
        return 0;
    }

    char *buf = NULL;
    size_t buf_cap = 0;
    Env *env = env_new();
    if (print_get_mode() == PRINT_LATEX)
        printf("%s [LaTeX]\n输入 exit 退出,:normal 切回普通模式\n",
               VERSION_STRING);
    else
        printf("%s  (输入exit退出, :latex切换LaTeX模式)\n",
               VERSION_STRING);
    while (1) {
        printf("ara> ");
        ssize_t len = getline(&buf, &buf_cap, stdin);
        if (len < 0) break;
        buf[strcspn(buf, "\n")] = 0;
        if (strcmp(buf, "exit") == 0) break;

        if (strcmp(buf, ":latex") == 0) {
            print_set_mode(PRINT_LATEX);
            printf("已切换到 LaTeX 模式\n");
            continue;
        }
        if (strcmp(buf, ":normal") == 0) {
            print_set_mode(PRINT_NORMAL);
            printf("已切换到普通模式\n");
            continue;
        }

        int has_content = 0;
        for (size_t i = 0; buf[i]; i++) {
            if (buf[i] != ' ' && buf[i] != '\t') { has_content = 1; break; }
        }
        if (!has_content) continue;

        if (strlen(buf) > MAX_INPUT_LEN) {
            fprintf(stderr, "错误：输入过长（上限 %d 字符）\n", MAX_INPUT_LEN);
            cleanup_round();
            continue;
        }
        run(env, buf);
    }
    cleanup_free(buf);
    env_free(env);
    functable_free(g_funcs);
    return 0;
}