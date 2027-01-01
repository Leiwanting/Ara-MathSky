/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* poly.c - 多项式运算 */
#include <stdlib.h>
#include <string.h>
#include "poly.h"
#include "simplify.h"
#include "error.h"

#include "cleanup.h"
Poly *poly_new(int degree) {
    Poly *p = cleanup_alloc(sizeof(Poly));
    p->coeffs = cleanup_alloc((degree + 1) * sizeof(Node *));
    for (int i = 0; i <= degree; i++)
        p->coeffs[i] = node_int(0);
    p->degree = degree;
    return p;
}

void poly_free(Poly *p) {
    if (!p) return;
    for (int i = 0; i <= p->degree; i++)
        node_free(p->coeffs[i]);
    cleanup_free(p->coeffs);
    cleanup_free(p);
}

static int is_zero_coeff(Node *n) {
    return n->type == N_INT && n->i == 0;
}

static void poly_normalize(Poly *p) {
    while (p->degree > 0 && is_zero_coeff(p->coeffs[p->degree]))
        p->degree--;
}

static int poly_is_zero(Poly *p) {
    for (int i = 0; i <= p->degree; i++)
        if (!is_zero_coeff(p->coeffs[i])) return 0;
    return 1;
}

Poly *poly_from_expr(Node *n, const char *var) {
    if (!n) return poly_new(0);

    if (n->type == N_SYM && strcmp(n->name, var) == 0) {
        Poly *p = poly_new(1);
        node_free(p->coeffs[1]);
        p->coeffs[1] = node_int(1);
        return p;
    }

    if (n->type == N_POW
        && n->pow.exp->type == N_INT
        && n->pow.exp->i >= 0
        && n->pow.exp->i <= 256) {
        long d = n->pow.exp->i;
        /* 快速路径：var^d */
        if (n->pow.base->type == N_SYM
            && strcmp(n->pow.base->name, var) == 0) {
            Poly *p = poly_new((int)d);
            node_free(p->coeffs[d]);
            p->coeffs[d] = node_int(1);
            return p;
        }
        /* v2.3 修复：任意多项式底数的非负整数幂。
           以前 (x+1)^2 会落到「常数项」分支，导致 gcd / factor /
           solve 把它当作与 var 无关的常数，给出错误结果。 */
        Poly *base = poly_from_expr(n->pow.base, var);
        Poly *acc = poly_new(0);
        node_free(acc->coeffs[0]);
        acc->coeffs[0] = node_int(1);
        for (long k = 0; k < d; k++) {
            Poly *r = poly_new(acc->degree + base->degree);
            for (int i = 0; i <= acc->degree; i++) {
                for (int j = 0; j <= base->degree; j++) {
                    Node *prod = simplify(node_mul(
                        node_clone(acc->coeffs[i]),
                        node_clone(base->coeffs[j])));
                    Node *sum = simplify(node_add(
                        node_clone(r->coeffs[i + j]), prod));
                    node_free(r->coeffs[i + j]);
                    r->coeffs[i + j] = sum;
                }
            }
            poly_free(acc);
            acc = r;
        }
        poly_free(base);
        poly_normalize(acc);
        return acc;
    }

    if (n->type == N_ADD) {
        Poly *acc = poly_from_expr(n->list.args[0], var);
        for (int i = 1; i < n->list.n; i++) {
            Poly *next = poly_from_expr(n->list.args[i], var);
            int max = acc->degree > next->degree ? acc->degree : next->degree;
            Poly *r = poly_new(max);
            for (int j = 0; j <= max; j++) {
                Node *ca = j <= acc->degree ? acc->coeffs[j] : NULL;
                Node *cb = j <= next->degree ? next->coeffs[j] : NULL;
                Node *sum;
                if (ca && cb)
                    sum = simplify(node_add(node_clone(ca), node_clone(cb)));
                else if (ca)
                    sum = node_clone(ca);
                else
                    sum = node_clone(cb);
                node_free(r->coeffs[j]);
                r->coeffs[j] = sum;
            }
            poly_free(acc);
            poly_free(next);
            acc = r;
        }
        poly_normalize(acc);
        return acc;
    }

    if (n->type == N_MUL) {
        Poly *acc = poly_from_expr(n->list.args[0], var);
        for (int i = 1; i < n->list.n; i++) {
            Poly *next = poly_from_expr(n->list.args[i], var);
            Poly *r = poly_new(acc->degree + next->degree);
            for (int j = 0; j <= acc->degree; j++) {
                for (int k = 0; k <= next->degree; k++) {
                    Node *prod = simplify(node_mul(
                        node_clone(acc->coeffs[j]),
                        node_clone(next->coeffs[k])));
                    Node *sum = simplify(node_add(
                        node_clone(r->coeffs[j + k]), prod));
                    node_free(r->coeffs[j + k]);
                    r->coeffs[j + k] = sum;
                }
            }
            poly_free(acc);
            poly_free(next);
            acc = r;
        }
        poly_normalize(acc);
        return acc;
    }

    Poly *p = poly_new(0);
    node_free(p->coeffs[0]);
    p->coeffs[0] = node_clone(n);
    return p;
}

Node *poly_to_expr(Poly *p, const char *var) {
    Node **terms = cleanup_alloc((p->degree + 1) * sizeof(Node *));
    int n = 0;
    for (int i = 0; i <= p->degree; i++) {
        Node *c = p->coeffs[i];
        if (is_zero_coeff(c)) continue;
        Node *term;
        if (i == 0) {
            term = node_clone(c);
        } else if (i == 1) {
            term = node_mul(node_clone(c), node_sym(var));
        } else {
            term = node_mul(node_clone(c),
                            node_pow(node_sym(var), node_int(i)));
        }
        terms[n++] = term;
    }
    if (n == 0) {
        cleanup_free(terms);
        return node_int(0);
    }
    if (n == 1) {
        Node *r = terms[0];
        cleanup_free(terms);
        return r;
    }
    Node *r = node_alloc_raw();
    r->type = N_ADD;
    r->list.args = terms;
    r->list.n = n;
    return r;
}

Poly *poly_div(Poly *a, Poly *b, Poly **rem) {
    if (poly_is_zero(b))
        error_throw("错误：除以零多项式");

    Poly *r = poly_new(a->degree);
    for (int i = 0; i <= a->degree; i++) {
        node_free(r->coeffs[i]);
        r->coeffs[i] = node_clone(a->coeffs[i]);
    }

    int q_deg = a->degree >= b->degree ? a->degree - b->degree : 0;
    Poly *q = poly_new(q_deg);

    while (!poly_is_zero(r) && r->degree >= b->degree) {
        int d = r->degree - b->degree;
        Node *lead_r = r->coeffs[r->degree];
        Node *lead_b = b->coeffs[b->degree];
        Node *t = simplify(node_mul(node_clone(lead_r),
            node_pow(node_clone(lead_b), node_int(-1))));

        Node *new_qd = simplify(node_add(node_clone(q->coeffs[d]),
                                          node_clone(t)));
        node_free(q->coeffs[d]);
        q->coeffs[d] = new_qd;

        for (int i = 0; i <= b->degree; i++) {
            Node *t_term = simplify(node_mul(node_clone(t),
                                              node_clone(b->coeffs[i])));
            Node *old = r->coeffs[i + d];
            Node *new_v = simplify(node_add(node_clone(old),
                                             node_neg(t_term)));
            node_free(old);
            r->coeffs[i + d] = new_v;
        }

        node_free(t);
        poly_normalize(r);
    }

    poly_normalize(q);
    *rem = r;
    return q;
}

Poly *poly_gcd(Poly *a, Poly *b) {
    Poly *x = poly_new(a->degree);
    for (int i = 0; i <= a->degree; i++) {
        node_free(x->coeffs[i]);
        x->coeffs[i] = node_clone(a->coeffs[i]);
    }
    Poly *y = poly_new(b->degree);
    for (int i = 0; i <= b->degree; i++) {
        node_free(y->coeffs[i]);
        y->coeffs[i] = node_clone(b->coeffs[i]);
    }

    while (!poly_is_zero(y)) {
        Poly *rem;
        Poly *q = poly_div(x, y, &rem);
        poly_free(q);
        poly_free(x);
        x = y;
        y = rem;
    }

    poly_free(y);

    Node *lead = x->coeffs[x->degree];
    if (!(lead->type == N_INT && lead->i == 1)) {
        Node *inv = simplify(node_pow(node_clone(lead), node_int(-1)));
        for (int i = 0; i <= x->degree; i++) {
            Node *v = simplify(node_mul(node_clone(x->coeffs[i]),
                                         node_clone(inv)));
            node_free(x->coeffs[i]);
            x->coeffs[i] = v;
        }
        node_free(inv);
    }

    return x;
}