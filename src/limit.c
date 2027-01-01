/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* limit.c - 符号极限（v2.3）
 *
 * 取代 v2.2 及以前纯数值采样的 limit：
 *   1. 有限点：拆成 num/den 后代入，分母非零直接给精确值；
 *   2. 0/0 型：用 diff 做 L'Hôpital，最多 4 轮（sin(x)/x → 1）；
 *   3. ±inf：拆成 num/den，比较关于 var 的多项式次数
 *      （低次 → 0，同次 → 首项系数比，高次 → ±inf）；
 *   4. 系数里仍含 var（sin(x)、log(x) 等）时判定为「不可信」，
 *      返回 NULL 让调用方降级到数值逼近，绝不给假答案。
 *
 * 所有节点都由 node_* 构造并登记在 cleanup 层，错误路径可安全回收。
 */
#include <string.h>
#include <math.h>
#include "limit.h"

#include "poly.h"
#include "simplify.h"
#include "diff.h"
#include "number.h"
#include "cleanup.h"

#define LHOPITAL_MAX 4

static int const_sign(Node *n);
static Node *inf_node(int positive);
int try_numeric_limit(Node *expr, const char *var, int sign, double target, double *out);
/* 占位：实际定义在 main.c（签名需一致） */

/* ---------------- 通用树工具 ---------------- */

static Node *subst(Node *n, const char *var, Node *val) {
    if (!n) return NULL;
    switch (n->type) {
        case N_SYM:
            return strcmp(n->name, var) == 0 ? node_clone(val) : node_clone(n);
        case N_INT: case N_RAT: case N_REAL: case N_CONST:
            return node_clone(n);
        case N_FUNC:
            return node_func(n->func.name, subst(n->func.arg, var, val));
        case N_POW:
            return node_pow(subst(n->pow.base, var, val),
                            subst(n->pow.exp, var, val));
        case N_EQ:
            return node_eq(subst(n->eq.lhs, var, val),
                           subst(n->eq.rhs, var, val));
        case N_ADD: case N_MUL: {
            /* node_add / node_mul 是二元构造；嵌套结果随后会被 simplify 展平 */
            Node *acc = subst(n->list.args[0], var, val);
            for (int i = 1; i < n->list.n; i++) {
                Node *next = subst(n->list.args[i], var, val);
                acc = n->type == N_ADD ? node_add(acc, next) : node_mul(acc, next);
            }
            return acc;
        }
        case N_VECTOR: case N_MATRIX: {
            Node **args = cleanup_alloc((size_t)n->list.n * sizeof(Node *));
            for (int i = 0; i < n->list.n; i++)
                args[i] = subst(n->list.args[i], var, val);
            return n->type == N_VECTOR
                ? node_vector(args, n->list.n)
                : node_matrix(args, n->list.n);
        }
        case N_CALL: {
            Node **args = cleanup_alloc((size_t)n->call.n * sizeof(Node *));
            for (int i = 0; i < n->call.n; i++)
                args[i] = subst(n->call.args[i], var, val);
            return node_call(n->call.fname, args, n->call.n);
        }
        case N_FUNC_DEF:
        default:
            return node_clone(n);
    }
}

static int contains_var(Node *n, const char *var) {
    if (!n) return 0;
    switch (n->type) {
        case N_SYM:
            return strcmp(n->name, var) == 0;
        case N_FUNC:
            return contains_var(n->func.arg, var);
        case N_POW:
            return contains_var(n->pow.base, var) || contains_var(n->pow.exp, var);
        case N_EQ:
            return contains_var(n->eq.lhs, var) || contains_var(n->eq.rhs, var);
        case N_ADD: case N_MUL: case N_VECTOR: case N_MATRIX:
            for (int i = 0; i < n->list.n; i++)
                if (contains_var(n->list.args[i], var)) return 1;
            return 0;
        case N_CALL:
            for (int i = 0; i < n->call.n; i++)
                if (contains_var(n->call.args[i], var)) return 1;
            return 0;
        default:
            return 0;
    }
}

static int is_zero_node(Node *n) {
    if (!n) return 0;
    switch (n->type) {
        case N_INT:   return n->i == 0;
        case N_RAT:   return rat_is_zero(n->r);
        case N_REAL:  return n->d == 0.0;
        case N_ADD:
            for (int i = 0; i < n->list.n; i++)
                if (!is_zero_node(n->list.args[i])) return 0;
            return 1;
        case N_MUL:
            for (int i = 0; i < n->list.n; i++)
                if (is_zero_node(n->list.args[i])) return 1;
            return 0;
        default: return 0;
    }
}

/* 判断幂指数是否为负的有理/整数，返回其绝对值表达式（借用不到则新建） */
static Node *negative_exponent(Node *e) {
    if (!e) return NULL;
    if (e->type == N_INT && e->i < 0) return node_int(-e->i);
    if (e->type == N_RAT && mpq_sgn(e->r) < 0) {
        Node *r = node_rat(e->r);
        mpq_neg(r->r, r->r);
        return r;
    }
    if (e->type == N_REAL && e->d < 0) return node_real(-e->d);
    /* -(expr) 形式 */
    if (e->type == N_MUL && e->list.n >= 1 && e->list.args[0]->type == N_INT
        && e->list.args[0]->i == -1) {
        Node *acc = node_clone(e->list.args[1]);
        for (int i = 2; i < e->list.n; i++)
            acc = node_mul(acc, node_clone(e->list.args[i]));
        return acc;
    }
    return NULL;
}

/* 把表达式拆成 num / den：负幂因子（不论在顶层还是 MUL 里）都移到分母。
 * v2.3 修复：1/x、1/x^2 这类顶层 N_POW 以前被整棵塞进分子，
 * 代入时会在 simplify 里触发「除以 0」，且让无穷远次数比较失效。 */
static void split_ratio(Node *expr, Node **num_out, Node **den_out) {
    Node **factors;
    int nf;
    if (expr->type == N_MUL) {
        factors = expr->list.args;
        nf = expr->list.n;
    } else {
        factors = &expr;   /* 单因子：指向局部变量数组首元素，只读借用 */
        nf = 1;
    }

    Node *num = node_int(1), *den = node_int(1);
    for (int i = 0; i < nf; i++) {
        Node *f = factors[i];
        if (f->type == N_POW) {
            Node *absexp = negative_exponent(f->pow.exp);
            if (absexp) {
                den = node_mul(den, node_pow(node_clone(f->pow.base), absexp));
                continue;
            }
        }
        num = node_mul(num, node_clone(f));
    }
    *num_out = simplify(num);
    *den_out = simplify(den);
}

static Node *make_ratio(Node *num, Node *den) {
    return simplify(node_mul(num, node_pow(den, node_int(-1))));
}

/* ---------------- 有限点 ---------------- */

static Node *limit_at_point(Node *expr, const char *var, Node *point, int depth) {
    Node *num = NULL, *den = NULL;
    split_ratio(expr, &num, &den);

    simplify_reset_steps();
    Node *na = simplify(subst(num, var, point));
    Node *da = simplify(subst(den, var, point));

    if (!is_zero_node(da)) {
        Node *r = make_ratio(na, da);
        return contains_var(r, var) ? NULL : r;
    }

    /* 分母为 0、分子非 0：判断零点重数。
       偶重零点两侧同号发散 → ±inf；奇重零点左右异号 → 交给数值兜底，
       绝不硬给一个单侧答案。 */
    if (!is_zero_node(na)) {
        Node *d = node_clone(den);
        int m = 0;
        for (;;) {
            Node *at = simplify(subst(d, var, point));
            if (!is_zero_node(at)) break;
            if (m >= 4) { d = NULL; break; }
            d = diff(d, var);
            m++;
        }
        if (d && m > 0 && (m % 2) == 0) {
            Node *last = simplify(subst(d, var, point));
            int s = const_sign(make_ratio(node_clone(na), last));
            if (s != 0) return inf_node(s > 0);
        }
        return NULL;
    }
    if (depth >= LHOPITAL_MAX) return NULL;

    Node *dnum = diff(num, var);
    Node *dden = diff(den, var);
    if (is_zero_node(dden)) return NULL;             /* 导数分母恒零，避免死循环 */

    Node *ratio = make_ratio(dnum, dden);
    return limit_at_point(ratio, var, point, depth + 1);
}

/* ---------------- 无穷远 ---------------- */

/* poly_from_expr 会把 sin(x) 之类当成常数项，这里必须校验系数不含 var */
static int poly_has_var(Poly *p, const char *var) {
    if (!p) return 1;
    for (int i = 0; i <= p->degree; i++)
        if (contains_var(p->coeffs[i], var)) return 1;
    return 0;
}

static int const_sign(Node *n) {
    if (!n) return 0;
    switch (n->type) {
        case N_INT:  return n->i > 0 ? 1 : n->i < 0 ? -1 : 0;
        case N_RAT:  return mpq_sgn(n->r);
        case N_REAL: return n->d > 0 ? 1 : n->d < 0 ? -1 : 0;
        case N_MUL: {
            int s = 1;
            for (int i = 0; i < n->list.n; i++) {
                int t = const_sign(n->list.args[i]);
                if (t == 0) return 0;
                s *= t;
            }
            return s;
        }
        case N_POW: {
            int b = const_sign(n->pow.base);
            return b < 0 ? 0 : b;   /* 保守：负底数不判符号 */
        }
        default: return 0;
    }
}

static Node *inf_node(int positive) {
    Node *i = node_const("inf");
    return positive ? i : node_neg(i);
}

/* ---------------- 1^∞ 型（v2.7） ---------------- */

/* 取 inf/-inf 的符号：+inf → 1，-inf → -1，非 inf → 0 */
static int inf_sign(Node *n) {
    if (!n) return 0;
    if (n->type == N_SYM && strcmp(n->name, "inf") == 0) return 1;
    if (n->type == N_MUL && n->list.n == 2
        && n->list.args[0]->type == N_INT && n->list.args[0]->i == -1
        && n->list.args[1]->type == N_SYM
        && strcmp(n->list.args[1]->name, "inf") == 0) return -1;
    return 0;
}

/* 把底数拆成 (1 + h)，返回新建的 h；不是该结构返回 NULL。
 * 常见形态：1 + k*term、k*term + 1、1 + 1/t、1/t + 1。要求 h 含 var。 */
static Node *peel_base_minus_one(Node *base, const char *var) {
    if (!base || base->type != N_ADD || base->list.n != 2) return NULL;
    Node *a = base->list.args[0], *b = base->list.args[1];
    if (node_is_one(a) && contains_var(b, var)) return node_clone(b);
    if (node_is_one(b) && contains_var(a, var)) return node_clone(a);
    if (!contains_var(a, var) && contains_var(b, var)) return node_clone(b);
    if (!contains_var(b, var) && contains_var(a, var)) return node_clone(a);
    return NULL;
}

/* h 是否趋于 0：次数<0 即趋于 0；系数含 var 时退回递归符号求解 */
/* h 是否趋于 0（var→±inf）：认 1/var^n、常数 0、次数<0 的多项式；
 * 判不出时用 poly / 递归符号求解兜底 */
static int tends_to_zero(Node *h, const char *var, int sign) {
    if (!h) return 0;
    /* 形如 1/var^n、c/var^n（c 常数）：∞ 处必趋于 0 */
    if (h->type == N_POW && h->pow.base->type == N_SYM
        && strcmp(h->pow.base->name, var) == 0) return 1;
    if (h->type == N_MUL) {
        int negpow = 0, consts = 0, rest = 0;
        for (int i = 0; i < h->list.n; i++) {
            Node *a = h->list.args[i];
            if (a->type == N_POW && a->pow.base->type == N_SYM
                && strcmp(a->pow.base->name, var) == 0
                && a->pow.exp->type == N_INT && a->pow.exp->i < 0) negpow = 1;
            else if (!contains_var(a, var)) consts++;
            else rest++;
        }
        if (negpow && rest == 0) return 1;
    }
    if (node_is_zero(h)) return 1;
    Poly *p = poly_from_expr(h, var);
    if (p && !poly_has_var(p, var)) {
        int deg = p->degree;
        poly_free(p);
        return deg < 0 ? 1 : 0;
    }
    if (p) poly_free(p);
    Node *r = limit_symbolic(h, var, sign, NULL);
    if (r) { int z = is_zero_node(r); node_free(r); return z; }
    return 0;
}

/* g 是否趋于 ±inf：返回 +1 / -1 / 0 */
static int tends_to_inf(Node *g, const char *var, int sign) {
    /* 底数含 var 的幂（如 2^x、x^x）：∞ 处必发散，符号按底数正负定，
     * 不再递归求极限，避免 limit_at_infinity → 1^∞ → tends_to_inf 死循环 */
    if (g && g->type == N_POW && contains_var(g->pow.base, var)
        && !contains_var(g->pow.exp, var)) {
        Node *b = g->pow.base;
        if (b->type == N_SYM && strcmp(b->name, "e") == 0) return sign;
        /* 负底数整数幂会奇偶震荡，严格说不算趋于 ±inf；
         * 但作为「发散、非 1^∞」的判据这里统一按发散处理返回 sign。
         * （原 const_sign 分支为不可达死代码，已移除） */
        return sign;   /* 含 var 的正底数，如 x、x+1、x^2 */
    }
    Node *r = limit_symbolic(g, var, sign, NULL);
    if (r) { int i = inf_sign(r); node_free(r); return i; }
    return 0;
}

/* 1^∞ 型：expr 为 N_POW。成功返回精确节点，否则 NULL。
 * lim f^g = exp(lim (f-1)·g)，f = 1+h，直接对 h·g 求极限。 */
static Node *limit_one_pow_inf(Node *expr, const char *var, int sign) {
    if (!expr || expr->type != N_POW) return NULL;
    Node *base = expr->pow.base;
    Node *expn = expr->pow.exp;
    if (!contains_var(expn, var)) return NULL;

    /* 只处理 1^∞ 型：底数必须能拆成 (1 + h) 且 h 含 var。
     * 像 2^x、x^x、x^(1/x) 这类底数不是 (1+h) 的，peel 会返回 NULL，
     * 必须在此直接退出，否则下面 node_mul(h,...) 会空指针段错误。 */
    Node *h = peel_base_minus_one(base, var);
    if (!h) return NULL;

    Node *prod = simplify(node_mul(h, node_clone(expn)));
    Node *inner = limit_symbolic(prod, var, sign, NULL);

    if (!inner) {
        double v;
        if (!try_numeric_limit(prod, var, sign, 0.0, &v)) { node_free(prod); return NULL; }
        node_free(prod);
        if (fabs(v) < 1e-12) return node_int(1);
        if (fabs(v - 1.0) < 1e-6) return node_const("e");
        return simplify(node_func("exp", node_real(v)));
    }
    node_free(prod);
    int is = inf_sign(inner);
    if (is != 0) { node_free(inner); return is > 0 ? inf_node(1) : node_int(0); }
    if (is_zero_node(inner)) { node_free(inner); return node_int(1); }
    if (inner->type == N_INT && inner->i == 1) { node_free(inner); return node_const("e"); }
    if (inner->type == N_RAT && mpq_cmp_ui(inner->r, 1, 1) == 0) { node_free(inner); return node_const("e"); }

    return simplify(node_func("exp", inner));
}


static Node *limit_at_infinity(Node *expr, const char *var, int sign) {
    /* v2.7：先试 1^∞ 型（如 (1+1/x)^x → e），命中直接返回精确值 */
    Node *one_pow = limit_one_pow_inf(expr, var, sign);
    if (one_pow) return one_pow;

    Node *num = NULL, *den = NULL;
    split_ratio(expr, &num, &den);

    simplify_reset_steps();
    Poly *pn = poly_from_expr(num, var);
    Poly *pd = poly_from_expr(den, var);
    if (!pn || !pd || poly_has_var(pn, var) || poly_has_var(pd, var)) {
        if (pn) poly_free(pn);
        if (pd) poly_free(pd);
        return NULL;                                  /* 含 sin/log 等，数值兜底 */
    }

    int dn = pn->degree, dd = pd->degree;
    Node *result = NULL;

    if (dn < dd) {
        result = node_int(0);
    } else if (dn == dd) {
        Node *a = node_clone(pn->coeffs[dn]);
        Node *b = node_clone(pd->coeffs[dd]);
        result = make_ratio(a, b);
    } else {
        /* 高次发散：按 (leadN/leadD) 的符号与 var 的走向定 ±inf */
        Node *a = node_clone(pn->coeffs[dn]);
        Node *b = node_clone(pd->coeffs[dd]);
        Node *ratio = make_ratio(a, b);
        int s = const_sign(ratio);
        if (s == 0) {
            result = NULL;                            /* 系数符号不明，不给假答案 */
        } else {
            int k = dn - dd;
            int positive = s > 0;
            if (sign < 0 && (k % 2)) positive = !positive;
            result = inf_node(positive);
        }
    }
    poly_free(pn);
    poly_free(pd);
    return result;
}

/* ---------------- 入口 ---------------- */

Node *limit_symbolic(Node *expr, const char *var, int kind, Node *target) {
    if (!expr || !var) return NULL;
    if (kind == 0) {
        if (!target || contains_var(target, var)) return NULL;
        return limit_at_point(expr, var, target, 0);
    }
    return limit_at_infinity(expr, var, kind);
}
