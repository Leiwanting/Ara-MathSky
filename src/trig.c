/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* trig.c - 三角恒等式显式变换（v2.3）
 *
 * 与默认化简器分开：和差化积、降幂是否「更简」取决于用途，
 * 因此做成 trigexpand / trigreduce 两个显式调用，不干扰既有输出。
 *
 * 约定：不释放输入树，返回一棵全新的树（所有子节点都 clone）。
 */
#include <string.h>
#include "trig.h"
#include "simplify.h"
#include "expand.h"
#include "cleanup.h"

/* ---------------- 通用递归变换 ---------------- */

typedef Node *(*RuleFn)(Node *n);

static Node *walk(Node *n, RuleFn rule) {
    if (!n) return NULL;
    Node *r = NULL;
    switch (n->type) {
        case N_INT:   r = node_int(n->i); break;
        case N_RAT:   r = node_rat(n->r); break;
        case N_REAL:  r = node_real(n->d); break;
        case N_SYM:   r = node_sym(n->name); break;
        case N_CONST: r = node_const(n->name); break;
        case N_FUNC:
            r = node_func(n->func.name, walk(n->func.arg, rule));
            break;
        case N_POW:
            r = node_pow(walk(n->pow.base, rule), walk(n->pow.exp, rule));
            break;
        case N_EQ:
            r = node_eq(walk(n->eq.lhs, rule), walk(n->eq.rhs, rule));
            break;
        case N_ADD: case N_MUL: {
            /* node_add / node_mul 是二元构造，折叠后由打印器与后续化简展平 */
            Node *acc = walk(n->list.args[0], rule);
            for (int i = 1; i < n->list.n; i++) {
                Node *next = walk(n->list.args[i], rule);
                acc = n->type == N_ADD ? node_add(acc, next) : node_mul(acc, next);
            }
            r = acc;
            break;
        }
        case N_VECTOR: case N_MATRIX: {
            Node **args = cleanup_alloc((size_t)n->list.n * sizeof(Node *));
            for (int i = 0; i < n->list.n; i++)
                args[i] = walk(n->list.args[i], rule);
            r = n->type == N_VECTOR
                ? node_vector(args, n->list.n)
                : node_matrix(args, n->list.n);
            break;
        }
        case N_CALL: {
            Node **args = cleanup_alloc((size_t)n->call.n * sizeof(Node *));
            for (int i = 0; i < n->call.n; i++)
                args[i] = walk(n->call.args[i], rule);
            r = node_call(n->call.fname, args, n->call.n);
            break;
        }
        case N_FUNC_DEF:
        default:
            r = node_clone(n);
            break;
    }
    Node *t = rule(r);
    if (t) {
        node_free(r);       /* 规则返回的树是全新构造，不借用 r 的子节点 */
        return t;
    }
    return r;
}

/* ---------------- 小工具 ---------------- */

static Node *half_of(Node *x) {
    return node_mul(node_rat_si(1, 2), x);
}
static Node *twice(Node *x) {
    return node_mul(node_int(2), x);
}
static Node *sq(Node *x) {
    return node_pow(x, node_int(2));
}
static Node *diff2(Node *a, Node *b) {
    return node_add(a, node_mul(node_int(-1), b));
}
static Node *sum2(Node *a, Node *b) {
    return node_add(a, b);
}

/* 匹配 c·u（c 为正整数），返回 u 的新树；c 写入 *coef */
static Node *match_scaled(Node *arg, long *coef) {
    if (arg->type != N_MUL || arg->list.n < 2) return NULL;
    long c = 1;
    int used = 0;
    for (int i = 0; i < arg->list.n; i++) {
        Node *f = arg->list.args[i];
        if (!used && f->type == N_INT && f->i > 0) {
            c = (long)f->i;
            used = 1;
        }
    }
    if (!used) return NULL;
    Node *u = NULL;
    int seen = 0;
    for (int i = 0; i < arg->list.n; i++) {
        Node *f = arg->list.args[i];
        if (!seen && f->type == N_INT && (long)f->i == c) { seen = 1; continue; }
        u = u ? node_mul(u, node_clone(f)) : node_clone(f);
    }
    *coef = c;
    return u ? u : node_int(1);
}

static int is_func(Node *n, const char *fname) {
    return n && n->type == N_FUNC && strcmp(n->func.name, fname) == 0;
}

/* 匹配 ±fname(expr)，返回参数的新树与符号 */
static Node *match_signed_func(Node *t, const char *fname, int *sign) {
    *sign = 1;
    if (is_func(t, fname)) return node_clone(t->func.arg);
    if (t->type == N_MUL && t->list.n == 2
        && t->list.args[0]->type == N_INT && t->list.args[0]->i == -1
        && is_func(t->list.args[1], fname)) {
        *sign = -1;
        return node_clone(t->list.args[1]->func.arg);
    }
    return NULL;
}

/* ---------------- trigexpand 规则 ---------------- */

static Node *expand_rule(Node *n) {
    if (!is_func(n, "sin") && !is_func(n, "cos")
        && !is_func(n, "tan")) return NULL;

    const char *f = n->func.name;
    Node *a = n->func.arg;

    /* 倍角：sin(2u) / cos(2u) / tan(2u) */
    long c = 0;
    Node *u = match_scaled(a, &c);
    if (u && c == 2) {
        Node *u2 = node_clone(u);
        if (strcmp(f, "sin") == 0) {
            Node *r = node_mul(twice(node_func("sin", u)), node_func("cos", u2));
            return r;
        }
        if (strcmp(f, "cos") == 0) {
            Node *s = node_func("sin", u);
            Node *co = node_func("cos", u2);
            return diff2(sq(co), sq(s));
        }
        /* tan(2u) = 2tan(u)/(1-tan(u)^2) */
        Node *t1 = node_func("tan", u);
        Node *t2 = node_func("tan", u2);
        Node *num = twice(t1);
        Node *den = diff2(node_int(1), sq(t2));
        return node_mul(num, node_pow(den, node_int(-1)));
    }

    /* 三倍角：sin(3u) / cos(3u) */
    if (u && c == 3) {
        if (strcmp(f, "sin") == 0) {
            Node *s1 = node_func("sin", u);
            Node *s2 = node_func("sin", node_clone(s1->func.arg));
            return diff2(node_mul(node_int(3), s1),
                         node_mul(node_int(4), node_pow(s2, node_int(3))));
        }
        if (strcmp(f, "cos") == 0) {
            Node *c1 = node_func("cos", u);
            Node *c2 = node_func("cos", node_clone(c1->func.arg));
            return diff2(node_mul(node_int(4), node_pow(c2, node_int(3))),
                         node_mul(node_int(3), c1));
        }
    }

    /* 和角：sin(A+B) / cos(A+B) */
    if (a->type == N_ADD && a->list.n == 2) {
        Node *A = node_clone(a->list.args[0]);
        Node *B = node_clone(a->list.args[1]);
        if (strcmp(f, "sin") == 0) {
            return sum2(
                node_mul(node_func("sin", A), node_func("cos", node_clone(B))),
                node_mul(node_func("cos", node_clone(A)), node_func("sin", B)));
        }
        if (strcmp(f, "cos") == 0) {
            return diff2(
                node_mul(node_func("cos", A), node_func("cos", node_clone(B))),
                node_mul(node_func("sin", node_clone(A)), node_func("sin", B)));
        }
    }
    return NULL;
}

Node *trig_expand(Node *expr) {
    if (!expr) return node_int(0);
    return walk(expr, expand_rule);
}

/* ---------------- trigreduce 规则 ---------------- */

static Node *reduce_rule(Node *n) {
    /* 降幂：sin(u)^2 → (1-cos(2u))/2，cos(u)^2 → (1+cos(2u))/2 */
    if (n->type == N_POW && n->pow.exp->type == N_INT
        && n->pow.exp->i >= 2 && (n->pow.exp->i % 2) == 0) {
        Node *b = n->pow.base;
        int is_sin = is_func(b, "sin"), is_cos = is_func(b, "cos");
        if (is_sin || is_cos) {
            Node *doubled = twice(node_clone(b->func.arg));
            Node *c = node_func("cos", doubled);
            Node *inner = is_sin
                ? diff2(node_int(1), c)
                : sum2(node_int(1), c);
            Node *base = half_of(inner);
            long half_exp = n->pow.exp->i / 2;
            return half_exp == 1 ? base : node_pow(base, node_int(half_exp));
        }
    }

    /* 和差化积：±sin(a) ± sin(b)、±cos(a) ± cos(b) */
    if (n->type == N_ADD && n->list.n == 2) {
        for (int fi = 0; fi < 2; fi++) {
            const char *fn = fi == 0 ? "sin" : "cos";
            int s1 = 0, s2 = 0;
            Node *a = match_signed_func(n->list.args[0], fn, &s1);
            Node *b = match_signed_func(n->list.args[1], fn, &s2);
            if (!a || !b) continue;

            /* (a+b)/2 与 (a-b)/2 */
            Node *halfsum = half_of(sum2(node_clone(a), node_clone(b)));
            Node *halfdiff = half_of(diff2(node_clone(a), node_clone(b)));
            Node *result = NULL;

            if (fi == 0) {                       /* sin */
                if (s1 > 0 && s2 > 0)           /* sin a + sin b */
                    result = node_mul(twice(node_func("sin", halfsum)),
                                      node_func("cos", halfdiff));
                else if (s1 > 0 && s2 < 0)      /* sin a - sin b */
                    result = node_mul(twice(node_func("cos", halfsum)),
                                      node_func("sin", halfdiff));
                else if (s1 < 0 && s2 > 0)      /* -sin a + sin b */
                    result = node_mul(node_int(-2),
                                      node_mul(node_func("cos", halfsum),
                                               node_func("sin", halfdiff)));
                else                             /* -sin a - sin b */
                    result = node_mul(node_int(-2),
                                      node_mul(node_func("sin", halfsum),
                                               node_func("cos", halfdiff)));
            } else {                             /* cos */
                if (s1 > 0 && s2 > 0)           /* cos a + cos b */
                    result = node_mul(twice(node_func("cos", halfsum)),
                                      node_func("cos", halfdiff));
                else if (s1 > 0 && s2 < 0)      /* cos a - cos b */
                    result = node_mul(node_int(-2),
                                      node_mul(node_func("sin", halfsum),
                                               node_func("sin", halfdiff)));
                else if (s1 < 0 && s2 > 0)      /* -cos a + cos b */
                    result = node_mul(twice(node_func("sin", halfsum)),
                                      node_func("sin", halfdiff));
                else                             /* -cos a - cos b */
                    result = node_mul(node_int(-2),
                                      node_mul(node_func("cos", halfsum),
                                               node_func("cos", halfdiff)));
            }
            return result;
        }
    }
    return NULL;
}

Node *trig_reduce(Node *expr) {
    if (!expr) return node_int(0);
    Node *r = walk(expr, reduce_rule);
    /* 降幂可能生成新的 cos(2u)^2（如 sin(u)^4），需多轮直到稳定；
       每轮都把幂次减半，最多 4 轮必然收敛。 */
    for (int round = 0; round < 4; round++) {
        Node *r2 = walk(r, reduce_rule);
        r2 = expand(r2);
        r2 = simplify(r2);
        if (node_same(r, r2)) { node_free(r); return r2; }
        node_free(r);
        r = r2;
    }
    return simplify(r);
}
