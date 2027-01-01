/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* rules.c - 函数化简规则 */
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include "rules.h"
#include "number.h"
#include "error.h"

#include "cleanup.h"
static int is_number(Node *n) {
    return n->type == N_INT || n->type == N_RAT;
}

static int is_int_val(Node *n, long long v) {
    return n->type == N_INT && n->i == v;
}

static int is_const_name(Node *n, const char *name) {
    return n->type == N_CONST && strcmp(n->name, name) == 0;
}

static Node *extract_neg(Node *arg) {
    if (arg->type != N_MUL) return NULL;
    if (arg->list.n != 2) return NULL;
    if (arg->list.args[0]->type != N_INT || arg->list.args[0]->i != -1)
        return NULL;
    return node_clone(arg->list.args[1]);
}

/* 提取 arg 里 π 的有理系数 c（arg = c·pi）。仅支持数值因子。 */
static int pi_coeff(Node *arg, Rational out) {
    if (!arg) return 0;
    if (arg->type == N_CONST && strcmp(arg->name, "pi") == 0) {
        rat_set_si(out, 1, 1);
        return 1;
    }
    if (arg->type != N_MUL) return 0;
    rat_set_si(out, 1, 1);
    int pi_count = 0;
    for (int i = 0; i < arg->list.n; i++) {
        Node *f = arg->list.args[i];
        if (f->type == N_CONST && strcmp(f->name, "pi") == 0) {
            pi_count++;
            continue;
        }
        if (f->type == N_RAT) {
            rat_mul(out, out, f->r);
        } else if (f->type == N_INT) {
            Rational t;
            rat_init(t);
            rat_from_int(t, (long)f->i);
            rat_mul(out, out, t);
            rat_clear(t);
        } else {
            return 0;
        }
    }
    return pi_count == 1;
}

/* 把 c·pi 精确折算成 k = 12c mod 24。
   仅当 12c 为整数时成立（覆盖 π/6、π/4、π/3、π/2 的所有倍数）。
   π 系数的分子分母都很小；超出 long 表示范围时直接判定为「非特殊角」。 */
static int pi_twelfth(Node *arg, long *k_out) {
    Rational c;
    rat_init(c);
    int ok = pi_coeff(arg, c);
    if (ok) {
        ok = 0;
        if (mpz_fits_slong_p(mpq_numref(c)) && mpz_fits_slong_p(mpq_denref(c))) {
            long p = mpz_get_si(mpq_numref(c));
            long q = mpz_get_si(mpq_denref(c));
            if (q != 0 && p <= LLONG_MAX / 12 && p >= LLONG_MIN / 12) {
                long t = 12 * p;
                if (t % q == 0) {
                    long k = (t / q) % 24;
                    if (k < 0) k += 24;
                    *k_out = k;
                    ok = 1;
                }
            }
        }
    }
    rat_clear(c);
    return ok;
}

/* 把 arg = base + c·pi 拆开，返回 k = 12c mod 24 与 base（借用） */
static int split_pi_shift(Node *arg, long *k12, Node **base_out) {
    if (arg->type != N_ADD || arg->list.n != 2) return 0;
    for (int i = 0; i < 2; i++) {
        Node *pa = arg->list.args[i];
        Node *pb = arg->list.args[1 - i];
        long k;
        if (pi_twelfth(pa, &k)) {
            *k12 = k;
            *base_out = pb;
            return 1;
        }
    }
    return 0;
}

static Node *sqrt_node(long v) {
    return node_func("sqrt", node_int(v));
}
static Node *half(Node *n) {
    return node_mul(node_rat_si(1, 2), n);
}
static Node *third(Node *n) {
    return node_mul(node_rat_si(1, 3), n);
}

/* (sqrt(6) ± sqrt(2))/4 */
static Node *quarter_sqrt_diff(int plus) {
    Node *s6 = sqrt_node(6);
    Node *s2 = sqrt_node(2);
    Node *inner = plus ? node_add(s6, s2) : node_add(s6, node_neg(s2));
    return node_mul(node_rat_si(1, 4), inner);
}

/* sin(k·pi/12) 的精确值；k 为奇数且非 3 的倍数（π/12 的奇数倍）返回 NULL */
static Node *sin_exact(long k) {
    long q = ((k % 24) + 24) % 24;
    switch (q) {
        case 0: case 12: return node_int(0);
        case 2: case 10: return node_rat_si(1, 2);
        case 14: case 22: return node_rat_si(-1, 2);
        case 6:  return node_int(1);
        case 18: return node_int(-1);
        case 3: case 9:   return half(sqrt_node(2));
        case 15: case 21: return node_neg(half(sqrt_node(2)));
        case 4: case 8:   return half(sqrt_node(3));
        case 16: case 20: return node_neg(half(sqrt_node(3)));
        /* π/12 的奇数倍：15°、75°、105°… */
        case 1: case 11:
            return quarter_sqrt_diff(0);
        case 5: case 7:
            return quarter_sqrt_diff(1);
        case 13: case 23:
            return node_neg(quarter_sqrt_diff(0));
        case 17: case 19:
            return node_neg(quarter_sqrt_diff(1));
        default: return NULL;
    }
}
/* cos θ = sin(θ + pi/2)，即 k 加 6 */
static Node *cos_exact(long k) {
    return sin_exact(((k % 24) + 24) % 24 + 6);
}
static Node *tan_exact(long k) {
    long q = ((k % 24) + 24) % 24;
    if (q == 6 || q == 18) return NULL;           /* tan 无定义 */
    switch (q) {
        case 0: case 12: return node_int(0);
        case 3: case 15: return node_int(1);
        case 9: case 21: return node_int(-1);
        case 4: case 16: return sqrt_node(3);
        case 8: case 20: return node_neg(sqrt_node(3));
        case 2: case 14: return third(sqrt_node(3));
        case 10: case 22: return node_neg(third(sqrt_node(3)));
        case 1: case 13:  return node_add(node_int(2), node_neg(sqrt_node(3)));
        case 5: case 17:  return node_add(node_int(2), sqrt_node(3));
        case 7: case 19:  return node_neg(node_add(node_int(2), sqrt_node(3)));
        case 11: case 23: return node_neg(node_add(node_int(2), node_neg(sqrt_node(3))));
        default: return NULL;
    }
}

/* 周期性 / 诱导公式：sin(base + c·pi)、cos、tan。
   base 允许带负号（如 pi - x），后续化简器会继续处理 sin(-x)。 */
static Node *shift_rule(const char *fname, long k, Node *base) {
    int is_sin = strcmp(fname, "sin") == 0;
    int is_cos = strcmp(fname, "cos") == 0;
    int is_tan = strcmp(fname, "tan") == 0;
    if (!is_sin && !is_cos && !is_tan) return NULL;
    if (k == 0) return node_func(fname, node_clone(base));       /* +2pi 整数倍 */
    if (k == 12) {                                               /* +pi */
        if (is_tan) return node_func("tan", node_clone(base));
        Node *f = node_func(fname, node_clone(base));
        return node_neg(f);
    }
    if (k == 6 || k == 18) {                                     /* ±pi/2 */
        if (is_tan) return NULL;
        if (is_sin) {
            Node *f = node_func("cos", node_clone(base));
            return k == 6 ? f : node_neg(f);
        }
        Node *f = node_func("sin", node_clone(base));
        return k == 6 ? node_neg(f) : f;
    }
    return NULL;
}

int rules_is_log(Node *n, Node **arg_out) {
    if (n->type != N_FUNC) return 0;
    if (strcmp(n->func.name, "log") != 0
        && strcmp(n->func.name, "ln") != 0) return 0;
    *arg_out = n->func.arg;
    return 1;
}

Node *rules_match_sincos_sq(Node *n, int *kind) {
    if (n->type != N_POW) return NULL;
    if (n->pow.exp->type != N_INT || n->pow.exp->i != 2) return NULL;
    Node *b = n->pow.base;
    if (b->type != N_FUNC) return NULL;
    if (strcmp(b->func.name, "sin") == 0) { *kind = 1; return b->func.arg; }
    if (strcmp(b->func.name, "cos") == 0) { *kind = 2; return b->func.arg; }
    return NULL;
}

int rules_match_sincos_pair(Node **factors, int nf, Node **u_out) {
    int has_sin = -1, has_cos = -1;
    Node *u_sin = NULL, *u_cos = NULL;
    for (int i = 0; i < nf; i++) {
        Node *f = factors[i];
        if (f->type != N_FUNC) continue;
        if (strcmp(f->func.name, "sin") == 0) {
            if (has_sin >= 0) return 0;
            has_sin = i;
            u_sin = f->func.arg;
        }
        if (strcmp(f->func.name, "cos") == 0) {
            if (has_cos >= 0) return 0;
            has_cos = i;
            u_cos = f->func.arg;
        }
    }
    if (has_sin < 0 || has_cos < 0) return 0;
    if (!node_same(u_sin, u_cos)) return 0;
    *u_out = u_sin;
    return 1;
}

static Node *make_pi_over(long long k) {
    Node *pi = node_const("pi");
    Node *r = node_rat_si(1, k);
    return node_mul(r, pi);
}

Node *rules_simplify_func(const char *fname, Node *arg) {
    if (strcmp(fname, "sin") == 0) {
        Node *neg_arg = extract_neg(arg);
        if (neg_arg) {
            Node *inner = node_func("sin", neg_arg);
            return node_neg(inner);
        }
        if (is_int_val(arg, 0)) return node_int(0);
        if (is_const_name(arg, "pi")) return node_int(0);
        long k;
        Node *base;
        if (split_pi_shift(arg, &k, &base)) {
            Node *r = shift_rule("sin", k, base);
            if (r) return r;
        }
        if (pi_twelfth(arg, &k)) {
            Node *v = sin_exact(k);
            if (v) return v;
        }
        return NULL;
    }
    if (strcmp(fname, "cos") == 0) {
        Node *neg_arg = extract_neg(arg);
        if (neg_arg) {
            return node_func("cos", neg_arg);
        }
        if (is_int_val(arg, 0)) return node_int(1);
        if (is_const_name(arg, "pi")) return node_int(-1);
        long k;
        Node *base;
        if (split_pi_shift(arg, &k, &base)) {
            Node *r = shift_rule("cos", k, base);
            if (r) return r;
        }
        if (pi_twelfth(arg, &k)) {
            Node *v = cos_exact(k);
            if (v) return v;
        }
        return NULL;
    }
    if (strcmp(fname, "tan") == 0) {
        Node *neg_arg = extract_neg(arg);
        if (neg_arg) {
            Node *inner = node_func("tan", neg_arg);
            return node_neg(inner);
        }
        if (is_int_val(arg, 0)) return node_int(0);
        if (is_const_name(arg, "pi")) return node_int(0);
        long k;
        Node *base;
        if (split_pi_shift(arg, &k, &base)) {
            Node *r = shift_rule("tan", k, base);
            if (r) return r;
        }
        if (pi_twelfth(arg, &k)) {
            if (k == 6 || k == 18)
                error_throw("错误：tan 在 pi/2 的奇数倍处无定义");
            Node *v = tan_exact(k);
            if (v) return v;
        }
        return NULL;
    }
    if (strcmp(fname, "asin") == 0) {
        if (is_int_val(arg, 0)) return node_int(0);
        if (is_int_val(arg, 1)) return make_pi_over(2);
        if (arg->type == N_INT && arg->i == -1)
            return node_neg(make_pi_over(2));
        return NULL;
    }
    if (strcmp(fname, "acos") == 0) {
        if (is_int_val(arg, 1)) return node_int(0);
        if (is_int_val(arg, 0)) return make_pi_over(2);
        if (arg->type == N_INT && arg->i == -1) return node_const("pi");
        return NULL;
    }
    if (strcmp(fname, "atan") == 0) {
        if (is_int_val(arg, 0)) return node_int(0);
        if (is_int_val(arg, 1)) return make_pi_over(4);
        if (arg->type == N_INT && arg->i == -1)
            return node_neg(make_pi_over(4));
        return NULL;
    }
    if (strcmp(fname, "sqrt") == 0) {
        if (is_int_val(arg, 0)) return node_int(0);
        if (is_int_val(arg, 1)) return node_int(1);
        if (arg->type == N_POW && arg->pow.exp->type == N_INT
            && arg->pow.exp->i == 2) {
            Node *inner = node_clone(arg->pow.base);
            return node_func("abs", inner);
        }
        if (arg->type == N_INT && arg->i > 0) {
            long long v = arg->i;
            long long sq = 1;
            long long rem = v;
            for (long long k = 2; k <= rem / k; k++) {
                while (rem % (k * k) == 0) {
                    sq *= k;
                    rem /= (k * k);
                }
            }
            if (rem == 1) return node_int(sq);
            if (sq == 1) return NULL;
            Node *inner = node_func("sqrt", node_int(rem));
            return node_mul(node_int(sq), inner);
        }
        if (arg->type == N_RAT && mpq_sgn(arg->r) > 0) {
            if (!mpz_fits_slong_p(mpq_numref(arg->r))
                || !mpz_fits_slong_p(mpq_denref(arg->r)))
                return NULL;
            long long np = mpz_get_si(mpq_numref(arg->r));
            long long nq = mpz_get_si(mpq_denref(arg->r));
            if (np <= 0 || nq <= 0) return NULL;

            /* 分母有理化：sqrt(np/nq) = sqrt(np*nq) / nq */
            if (nq != 0 && np > LLONG_MAX / nq) return NULL;
            long long num = np * nq;
            long long den = nq;

            long long sq = 1, rem = num;
            for (long long k = 2; k <= rem / k; k++) {
                while (rem % (k * k) == 0) { sq *= k; rem /= (k * k); }
            }

            Rational coef;
            rat_init(coef);
            rat_set_si(coef, sq, den);
            Node *coef_node = node_rat(coef);
            rat_clear(coef);

            if (rem == 1) return coef_node;
            Node *inner = node_func("sqrt", node_int(rem));
            return node_mul(coef_node, inner);
        }
        if (arg->type == N_INT && arg->i < 0) {
            if (arg->i == LLONG_MIN) return NULL;
            long long v = -arg->i;
            long long sq = 1;
            long long rem = v;
            for (long long k = 2; k <= rem / k; k++) {
                while (rem % (k * k) == 0) {
                    sq *= k;
                    rem /= (k * k);
                }
            }
            Node *i = node_const("i");
            if (rem == 1) {
                if (sq == 1) return i;
                return node_mul(node_int(sq), i);
            }
            Node *inner = node_func("sqrt", node_int(rem));
            Node *coef = node_mul(node_int(sq), inner);
            return node_mul(coef, i);
        }
        return NULL;
    }
    if (strcmp(fname, "exp") == 0) {
        if (is_int_val(arg, 0)) return node_int(1);
        Node *inner;
        if (rules_is_log(arg, &inner)) {
            return node_clone(inner);
        }
        return NULL;
    }
    if (strcmp(fname, "log") == 0 || strcmp(fname, "ln") == 0) {
        if (is_int_val(arg, 1)) return node_int(0);
        if (is_const_name(arg, "e")) return node_int(1);
        if (arg->type == N_FUNC && strcmp(arg->func.name, "exp") == 0) {
            return node_clone(arg->func.arg);
        }
        if (arg->type == N_POW && is_const_name(arg->pow.base, "e")) {
            return node_clone(arg->pow.exp);
        }
        return NULL;
    }
    if (strcmp(fname, "abs") == 0) {
        if (is_number(arg)) {
            Rational r;
            rat_init(r);
            if (arg->type == N_INT) {
                rat_from_int(r, arg->i);
            } else {
                rat_set(r, arg->r);
            }
            mpq_abs(r, r);
            Node *out;
            if (rat_is_int(r) && mpz_fits_slong_p(mpq_numref(r))) {
                out = node_int(mpz_get_si(mpq_numref(r)));
            } else {
                out = node_rat(r);
            }
            rat_clear(r);
            return out;
        }
        Node *neg_arg = extract_neg(arg);
        if (neg_arg) {
            return node_func("abs", neg_arg);
        }
        if (arg->type == N_FUNC && strcmp(arg->func.name, "abs") == 0) {
            return node_clone(arg);
        }
        if (arg->type == N_POW && arg->pow.exp->type == N_INT
            && arg->pow.exp->i == 2) {
            return node_clone(arg);
        }
        return NULL;
    }
    if (strcmp(fname, "sign") == 0) {
        if (is_number(arg)) {
            int sgn;
            if (arg->type == N_INT) {
                sgn = (arg->i > 0) - (arg->i < 0);
            } else {
                sgn = mpq_sgn(arg->r);
            }
            if (sgn == 0) return node_int(0);
            if (sgn > 0) return node_int(1);
            return node_int(-1);
        }
        if (arg->type == N_FUNC && strcmp(arg->func.name, "abs") == 0) {
            Node *inner = node_clone(arg->func.arg);
            return node_func("sign", inner);
        }
        return NULL;
    }
    return NULL;
}