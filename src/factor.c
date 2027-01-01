/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* factor.c - 因式分解 */
#include <stdlib.h>
#include <string.h>
#include "factor.h"
#include "expand.h"
#include "simplify.h"
#include "poly.h"
#include "error.h"

#include "cleanup.h"
static Node *rat_to_node(Rational r) {
    if (rat_is_int(r) && mpz_fits_slong_p(mpq_numref(r))) {
        return node_int(mpz_get_si(mpq_numref(r)));
    }
    return node_rat(r);
}

static int split_term(Node *t, Rational *coeff, Node **base) {
    if (t->type == N_INT) {
        if (t->i < 0) {
            rat_init(*coeff);
            rat_from_int(*coeff, -t->i);
            *base = node_int(1);
            return -1;
        }
        rat_init(*coeff);
        rat_from_int(*coeff, t->i);
        *base = node_int(1);
        return 1;
    }
    if (t->type == N_RAT) {
        rat_init(*coeff);
        if (mpq_sgn(t->r) < 0) {
            mpq_neg(*coeff, t->r);
            *base = node_int(1);
            return -1;
        }
        mpq_set(*coeff, t->r);
        *base = node_int(1);
        return 1;
    }
    if (t->type == N_MUL && t->list.n >= 2) {
        Node *f0 = t->list.args[0];
        int sign = 1;
        rat_init(*coeff);
        if (f0->type == N_INT) {
            if (f0->i < 0) { sign = -1; rat_from_int(*coeff, -f0->i); }
            else rat_from_int(*coeff, f0->i);
        } else if (f0->type == N_RAT) {
            if (mpq_sgn(f0->r) < 0) { sign = -1; mpq_neg(*coeff, f0->r); }
            else mpq_set(*coeff, f0->r);
        } else {
            rat_from_int(*coeff, 1);
            *base = node_clone(t);
            return 1;
        }
        int nb = t->list.n - 1;
        if (nb == 1) {
            *base = node_clone(t->list.args[1]);
        } else {
            Node **args = cleanup_alloc(nb * sizeof(Node *));
            for (int i = 1; i < t->list.n; i++)
                args[i - 1] = node_clone(t->list.args[i]);
            Node *r = node_alloc_raw();
            r->type = N_MUL;
            r->list.args = args;
            r->list.n = nb;
            *base = r;
        }
        return sign;
    }
    rat_init(*coeff);
    rat_from_int(*coeff, 1);
    *base = node_clone(t);
    return 1;
}

static long long isqrt_ll(long long v) {
    if (v < 0) return -1;
    if (v == 0) return 0;
    for (long long r = 1; r * r <= v; r++)
        if (r * r == v) return r;
    return -1;
}

static int rat_perfect_square(Rational r, long long *np, long long *nq) {
    if (mpq_sgn(r) < 0) return 0;
    if (!mpz_fits_slong_p(mpq_numref(r))) return 0;
    if (!mpz_fits_slong_p(mpq_denref(r))) return 0;
    long p = mpz_get_si(mpq_numref(r));
    long q = mpz_get_si(mpq_denref(r));
    long long a = isqrt_ll(p);
    long long b = isqrt_ll(q);
    if (a < 0 || b < 0) return 0;
    *np = a; *nq = b;
    return 1;
}

static int contains_var_helper(Node *n, const char *var) {
    if (!n) return 0;
    if (n->type == N_SYM && strcmp(n->name, var) == 0) return 1;
    switch (n->type) {
        case N_ADD:
        case N_MUL:
        case N_VECTOR:
        case N_MATRIX:
            for (int i = 0; i < n->list.n; i++)
                if (contains_var_helper(n->list.args[i], var)) return 1;
            return 0;
        case N_POW:
            return contains_var_helper(n->pow.base, var)
                || contains_var_helper(n->pow.exp, var);
        case N_FUNC:
            return contains_var_helper(n->func.arg, var);
        default:
            return 0;
    }
}

static Node *as_square_base(Node *t) {
    if (t->type == N_POW && t->pow.exp->type == N_INT
        && t->pow.exp->i % 2 == 0 && t->pow.exp->i > 0) {
        long long half = t->pow.exp->i / 2;
        if (half == 1) return node_clone(t->pow.base);
        return node_pow(node_clone(t->pow.base), node_int(half));
    }
    if (t->type == N_INT && t->i > 0) {
        long long r = isqrt_ll(t->i);
        if (r > 0) return node_int(r);
        return NULL;
    }
    if (t->type == N_RAT && mpq_sgn(t->r) > 0) {
        if (!mpz_fits_slong_p(mpq_numref(t->r))
            || !mpz_fits_slong_p(mpq_denref(t->r)))
            return NULL;
        long p = mpz_get_si(mpq_numref(t->r));
        long q = mpz_get_si(mpq_denref(t->r));
        long long rp = isqrt_ll(p);
        long long rq = isqrt_ll(q);
        if (rp > 0 && rq > 0) return node_rat_si(rp, rq);
        return NULL;
    }
    if (t->type == N_MUL && t->list.n == 2) {
        Node *f0 = t->list.args[0];
        Node *f1 = t->list.args[1];
        Node *coef = NULL, *pw = NULL;
        if (f0->type == N_INT) { coef = f0; pw = f1; }
        else if (f1->type == N_INT) { coef = f1; pw = f0; }
        if (!coef || !pw) return NULL;
        if (pw->type != N_POW || pw->pow.exp->type != N_INT
            || pw->pow.exp->i % 2 != 0 || pw->pow.exp->i <= 0) return NULL;
        long long r = isqrt_ll(coef->i);
        if (r <= 0) return NULL;
        long long half = pw->pow.exp->i / 2;
        Node *base = (half == 1) ? node_clone(pw->pow.base)
                                  : node_pow(node_clone(pw->pow.base),
                                             node_int(half));
        return node_mul(node_int(r), base);
    }
    return NULL;
}

static Node *try_diff_squares(Node *n) {
    if (n->type != N_ADD || n->list.n != 2) return NULL;

    Node *t1 = n->list.args[0];
    Node *t2 = n->list.args[1];

    Rational c1, c2;
    Node *b1, *b2;
    int s1 = split_term(t1, &c1, &b1);
    int s2 = split_term(t2, &c2, &b2);

    if (s1 == s2) {
        node_free(b1); node_free(b2);
        rat_clear(c1); rat_clear(c2);
        return NULL;
    }

    Node *b_pos = (s1 > 0) ? b1 : b2;
    Node *b_neg = (s1 > 0) ? b2 : b1;

    Node *a = as_square_base(b_pos);
    Node *b = as_square_base(b_neg);

    if (!a || !b) {
        if (a) node_free(a);
        if (b) node_free(b);
        node_free(b1); node_free(b2);
        rat_clear(c1); rat_clear(c2);
        return NULL;
    }

    long long r1 = -1, r2 = -1;
    if (rat_is_int(c1) && rat_is_int(c2)) {
        if (!mpz_fits_slong_p(mpq_numref(c1))
            || !mpz_fits_slong_p(mpq_numref(c2))) {
            node_free(a); node_free(b);
            node_free(b1); node_free(b2);
            rat_clear(c1); rat_clear(c2);
            return NULL;
        }
        long long rc1 = isqrt_ll(mpz_get_si(mpq_numref(c1)));
        long long rc2 = isqrt_ll(mpz_get_si(mpq_numref(c2)));
        if (s1 > 0) {
            r1 = rc1; r2 = rc2;
        } else {
            r1 = rc2; r2 = rc1;
        }
    }

    if (r1 < 0 || r2 < 0) {
        node_free(a); node_free(b);
        node_free(b1); node_free(b2);
        rat_clear(c1); rat_clear(c2);
        return NULL;
    }

    Node *a2 = node_mul(node_int(r1), a);
    Node *b2n = node_mul(node_int(r2), b);

    Node *a_m_b = node_add(node_clone(a2), node_neg(node_clone(b2n)));
    Node *a_p_b = node_add(node_clone(a2), node_clone(b2n));
    Node *result = node_mul(a_m_b, a_p_b);

    node_free(a2);
    node_free(b2n);
    node_free(b1);
    node_free(b2);
    rat_clear(c1); rat_clear(c2);
    return result;
}

static Node *try_perfect_square(Node *n) {
    if (n->type != N_ADD || n->list.n != 3) return NULL;

    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            if (i == j) continue;
            int k = 3 - i - j;
            if (k == i || k == j) continue;

            Rational c1, c2, cc;
            Node *b1, *b2, *bc;
            int s1 = split_term(n->list.args[i], &c1, &b1);
            int s2 = split_term(n->list.args[j], &c2, &b2);
            int sc = split_term(n->list.args[k], &cc, &bc);

            if (s1 != 1 || s2 != 1 || !rat_is_one(c1) || !rat_is_one(c2)) {
                node_free(b1); node_free(b2); node_free(bc);
                rat_clear(c1); rat_clear(c2); rat_clear(cc);
                continue;
            }

            Node *a = as_square_base(b1);
            Node *b = as_square_base(b2);

            if (!a || !b) {
                if (a) node_free(a);
                if (b) node_free(b);
                node_free(b1); node_free(b2); node_free(bc);
                rat_clear(c1); rat_clear(c2); rat_clear(cc);
                continue;
            }

            if (!(mpq_cmp_ui(cc, 2, 1) == 0 || mpq_cmp_si(cc, -2, 1) == 0)) {
                node_free(a); node_free(b);
                node_free(b1); node_free(b2); node_free(bc);
                rat_clear(c1); rat_clear(c2); rat_clear(cc);
                continue;
            }

            Node *ab = node_mul(node_clone(a), node_clone(b));
            Node *ab_s = simplify(ab);
            int match = node_same(ab_s, bc);
            node_free(ab_s);

            if (!match) {
                node_free(a); node_free(b);
                node_free(b1); node_free(b2); node_free(bc);
                rat_clear(c1); rat_clear(c2); rat_clear(cc);
                continue;
            }

            Node *b_signed = (sc > 0) ? node_clone(b) : node_neg(node_clone(b));
            Node *a_pb = node_add(node_clone(a), b_signed);
            Node *result = node_pow(a_pb, node_int(2));

            node_free(a); node_free(b);
            node_free(b1); node_free(b2); node_free(bc);
            rat_clear(c1); rat_clear(c2); rat_clear(cc);
            return result;
        }
    }
    return NULL;
}

static Node *try_quadratic(Node *n, const char *var) {
    if (n->type != N_ADD) return NULL;

    Rational coeffs[3];
    for (int i = 0; i < 3; i++) {
        rat_init(coeffs[i]);
        rat_from_int(coeffs[i], 0);
    }

    for (int i = 0; i < n->list.n; i++) {
        Node *t = n->list.args[i];
        Rational c;
        Node *base;
        int s = split_term(t, &c, &base);
        if (s < 0) {
            mpq_neg(c, c);
        }

        if (base->type == N_SYM && strcmp(base->name, var) == 0) {
            rat_add(coeffs[1], coeffs[1], c);
            node_free(base);
        } else if (base->type == N_POW
                   && base->pow.base->type == N_SYM
                   && strcmp(base->pow.base->name, var) == 0
                   && base->pow.exp->type == N_INT
                   && base->pow.exp->i == 2) {
            rat_add(coeffs[2], coeffs[2], c);
            node_free(base);
        } else if (!contains_var_helper(base, var)) {
            rat_add(coeffs[0], coeffs[0], c);
            node_free(base);
        } else {
            node_free(base);
            rat_clear(c);
            for (int k = 0; k < 3; k++) rat_clear(coeffs[k]);
            return NULL;
        }
        rat_clear(c);
    }

    if (rat_is_zero(coeffs[2])) {
        for (int k = 0; k < 3; k++) rat_clear(coeffs[k]);
        return NULL;
    }

    Rational b2, four_ac, d;
    rat_init(b2); rat_init(four_ac); rat_init(d);
    rat_mul(b2, coeffs[1], coeffs[1]);
    Rational four, tmp;
    rat_init(four); rat_init(tmp);
    rat_from_int(four, 4);
    rat_mul(tmp, four, coeffs[2]);
    rat_mul(four_ac, tmp, coeffs[0]);
    rat_sub(d, b2, four_ac);
    rat_clear(four); rat_clear(tmp);

    Rational sqrt_d;
    rat_init(sqrt_d);

    long long sn, sd;
    int has_rat_sqrt = rat_perfect_square(d, &sn, &sd);
    if (has_rat_sqrt) {
        rat_set_si(sqrt_d, sn, sd);
    } else if (mpq_sgn(d) < 0) {
        /* 判别式为负：sqrt(d) = i * sqrt(-d)，用符号 i */
        Rational neg_d;
        rat_init(neg_d);
        mpq_neg(neg_d, d);
        long long nn, nd;
        if (rat_perfect_square(neg_d, &nn, &nd)) {
            /* sqrt(-d) 是有理数：sqrt(d) = i * (nn/nd) */
            Rational inner;
            rat_init(inner);
            rat_set_si(inner, nn, nd);
            Node *i_node = node_const("i");
            Node *inner_node = rat_to_node(inner);
            Node *sqrt_d_node = node_mul(inner_node, i_node);
            rat_clear(inner);
            rat_clear(neg_d);

            /* 根 r1, r2 = (-b ± sqrt_d) / (2a) */
            Rational neg_b, two_a, r1, r2, t1, t2;
            rat_init(neg_b); rat_init(two_a); rat_init(r1); rat_init(r2);
            rat_init(t1); rat_init(t2);
            mpq_neg(neg_b, coeffs[1]);
            rat_from_int(two_a, 2);
            rat_mul(two_a, two_a, coeffs[2]);

            Node *neg_b_node = rat_to_node(neg_b);
            Node *two_a_node = rat_to_node(two_a);

            Node *num1 = node_add(node_clone(neg_b_node),
                                  node_clone(sqrt_d_node));
            Node *num2 = node_add(node_clone(neg_b_node),
                                  node_neg(node_clone(sqrt_d_node)));
            Node *f1 = node_add(node_sym(var),
                                node_neg(simplify(node_mul(
                                    num1,
                                    node_pow(node_clone(two_a_node),
                                             node_int(-1))))));
            Node *f2 = node_add(node_sym(var),
                                node_neg(simplify(node_mul(
                                    num2,
                                    node_pow(node_clone(two_a_node),
                                             node_int(-1))))));
            Node *mul = node_mul(f1, f2);
            Node *result;
            if (rat_is_one(coeffs[2])) {
                result = mul;
            } else {
                result = node_mul(rat_to_node(coeffs[2]), mul);
            }

            node_free(neg_b_node); node_free(two_a_node);
            node_free(sqrt_d_node);
            rat_clear(neg_b); rat_clear(two_a); rat_clear(r1); rat_clear(r2);
            rat_clear(t1); rat_clear(t2);
            rat_clear(b2); rat_clear(four_ac); rat_clear(d);
            rat_clear(sqrt_d);
            for (int k = 0; k < 3; k++) rat_clear(coeffs[k]);
            return result;
        }
        rat_clear(neg_d);
        /* sqrt(-d) 不是有理数，放弃 */
        rat_clear(b2); rat_clear(four_ac); rat_clear(d);
        rat_clear(sqrt_d);
        for (int k = 0; k < 3; k++) rat_clear(coeffs[k]);
        return NULL;
    } else {
        /* 判别式为正但不是完全平方，放弃 */
        rat_clear(b2); rat_clear(four_ac); rat_clear(d);
        rat_clear(sqrt_d);
        for (int k = 0; k < 3; k++) rat_clear(coeffs[k]);
        return NULL;
    }

    /* 判别式是完全平方，走原有路径 */
    Rational neg_b, two_a, r1, r2, t1, t2;
    rat_init(neg_b); rat_init(two_a); rat_init(r1); rat_init(r2);
    rat_init(t1); rat_init(t2);
    mpq_neg(neg_b, coeffs[1]);
    rat_from_int(two_a, 2);
    rat_mul(two_a, two_a, coeffs[2]);
    rat_add(t1, neg_b, sqrt_d);
    rat_div(r1, t1, two_a);
    rat_sub(t2, neg_b, sqrt_d);
    rat_div(r2, t2, two_a);

    Node *f1 = node_add(node_sym(var), node_neg(rat_to_node(r1)));
    Node *f2 = node_add(node_sym(var), node_neg(rat_to_node(r2)));
    Node *mul = node_mul(f1, f2);
    Node *result;
    if (rat_is_one(coeffs[2])) {
        result = mul;
    } else {
        result = node_mul(rat_to_node(coeffs[2]), mul);
    }

    rat_clear(b2); rat_clear(four_ac); rat_clear(d);
    rat_clear(sqrt_d);
    rat_clear(neg_b); rat_clear(two_a); rat_clear(r1); rat_clear(r2);
    rat_clear(t1); rat_clear(t2);
    for (int k = 0; k < 3; k++) rat_clear(coeffs[k]);
    return result;
}

/* ===== 有理根定理 ===== */

static long long *divisors(long long n, int *count) {
    if (n < 0) n = -n;
    long long *arr = cleanup_alloc(128 * sizeof(long long));
    int cap = 128, cnt = 0;
    for (long long d = 1; d * d <= n; d++) {
        if (n % d == 0) {
            if (cnt + 2 > cap) { cap *= 2; arr = xrealloc(arr, cap * sizeof(long long)); }
            arr[cnt++] = d;
            arr[cnt++] = -d;
            long long e = n / d;
            if (e != d) {
                if (cnt + 2 > cap) { cap *= 2; arr = xrealloc(arr, cap * sizeof(long long)); }
                arr[cnt++] = e;
                arr[cnt++] = -e;
            }
        }
    }
    *count = cnt;
    return arr;
}

static Node *try_rational_roots(Node *e, const char *var) {
    Poly *P = poly_from_expr(e, var);
    int deg = P->degree;
    if (deg < 3) { poly_free(P); return NULL; }

    Node *c0 = P->coeffs[0];
    Node *cN = P->coeffs[deg];

    long long cp = 0;
    if (c0->type == N_INT) {
        cp = c0->i < 0 ? -c0->i : c0->i;
    } else if (c0->type == N_RAT) {
        if (!mpz_fits_slong_p(mpq_numref(c0->r))
            || mpz_cmp_ui(mpq_denref(c0->r), 1) != 0) {
            poly_free(P); return NULL;
        }
        cp = mpz_get_si(mpq_numref(c0->r));
        if (cp < 0) cp = -cp;
    } else {
        poly_free(P); return NULL;
    }

    long long lp = 0;
    if (cN->type == N_INT) {
        lp = cN->i < 0 ? -cN->i : cN->i;
    } else if (cN->type == N_RAT) {
        if (!mpz_fits_slong_p(mpq_numref(cN->r))
            || mpz_cmp_ui(mpq_denref(cN->r), 1) != 0) {
            poly_free(P); return NULL;
        }
        lp = mpz_get_si(mpq_numref(cN->r));
        if (lp < 0) lp = -lp;
    } else {
        poly_free(P); return NULL;
    }

    if (cp == 0) {
        poly_free(P);
        return node_sym(var);
    }

    int np, nq;
    long long *ps = divisors(cp, &np);
    long long *qs = divisors(lp, &nq);

    Node *found = NULL;

    for (int i = 0; i < np && !found; i++) {
        for (int j = 0; j < nq; j++) {
            long long p = ps[i];
            long long q = qs[j];
            if (q <= 0) continue;

            Poly *dp = poly_new(1);
            node_free(dp->coeffs[0]);
            node_free(dp->coeffs[1]);
            dp->coeffs[0] = node_int(-p);
            dp->coeffs[1] = node_int(q);

            Poly *rem;
            Poly *Q = poly_div(P, dp, &rem);

            int is_root = 1;
            for (int k = 0; k <= rem->degree; k++) {
                Node *cv = rem->coeffs[k];
                if (!(cv->type == N_INT && cv->i == 0)
                    && !(cv->type == N_RAT && mpq_sgn(cv->r) == 0)) {
                    is_root = 0;
                    break;
                }
            }

            poly_free(Q);
            poly_free(rem);

            if (is_root) {
                found = node_add(node_mul(node_int(q), node_sym(var)),
                                 node_int(-p));
                poly_free(dp);
                break;
            }
            poly_free(dp);
        }
    }

    cleanup_free(ps);
    cleanup_free(qs);
    poly_free(P);
    return found;
}

static const char *extract_var(Node *n) {
    if (!n) return NULL;
    if (n->type == N_SYM) return n->name;
    if (n->type == N_ADD) {
        for (int i = 0; i < n->list.n; i++) {
            const char *v = extract_var(n->list.args[i]);
            if (v) return v;
        }
        return NULL;
    }
    if (n->type == N_MUL) {
        for (int i = 0; i < n->list.n; i++) {
            const char *v = extract_var(n->list.args[i]);
            if (v) return v;
        }
        return NULL;
    }
    if (n->type == N_POW) return extract_var(n->pow.base);
    return NULL;
}

static Node *factor_rec(Node *e, const char *var) {
    if (e->type != N_ADD) return e;

    Node *r = try_diff_squares(e);
    if (r) {
        Node *a = r->list.args[0];
        Node *b = r->list.args[1];
        cleanup_free(r->list.args);
        node_unregister(r);
        cleanup_free(r);

        Node *f1 = factor_rec(a, var);
        Node *f2 = factor_rec(b, var);
        return node_mul(f1, f2);
    }

    r = try_perfect_square(e);
    if (r) {
        Node *inner = r->pow.base;
        Node *ex = r->pow.exp;
        r->pow.base = NULL;
        r->pow.exp = NULL;
        node_free(r);
        node_free(ex);
        Node *f1 = factor_rec(inner, var);
        return node_pow(f1, node_int(2));
    }

    r = try_quadratic(e, var);
    if (r) return r;

    Node *root = try_rational_roots(e, var);
    if (root) {
        Poly *P = poly_from_expr(e, var);
        Poly *dp = poly_from_expr(root, var);
        Poly *rem;
        Poly *Q = poly_div(P, dp, &rem);

        int exact = 1;
        for (int k = 0; k <= rem->degree; k++) {
            Node *cv = rem->coeffs[k];
            if (!(cv->type == N_INT && cv->i == 0)
                && !(cv->type == N_RAT && mpq_sgn(cv->r) == 0)) {
                exact = 0;
                break;
            }
        }

        if (!exact) {
            poly_free(P);
            poly_free(dp);
            poly_free(Q);
            poly_free(rem);
            return e;
        }

        Node *q_expr = poly_to_expr(Q, var);
        poly_free(P);
        poly_free(dp);
        poly_free(Q);
        poly_free(rem);

        Node *qf = factor_rec(q_expr, var);
        Node *result = node_mul(root, qf);
        return result;
    }

    return e;
}

Node *factor(Node *n) {
    if (!n) return NULL;

    Node *e = expand(n);
    e = simplify(e);

    const char *var = extract_var(e);
    if (!var) return e;

    Node *e2 = node_clone(e);
    Node *r = factor_rec(e2, var);
    node_free(e);
    return simplify(r);
}