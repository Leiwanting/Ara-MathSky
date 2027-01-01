/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* simplify.c - 化简器 */
#include <stdlib.h>
#include <string.h>
#include "simplify.h"
#include "order.h"
#include "rules.h"
#include "error.h"

#include "cleanup.h"
static long g_simplify_steps = 0;
#define SIMPLIFY_MAX_STEPS 1000000

void simplify_reset_steps(void) {
    g_simplify_steps = 0;
}

static Node *simplify_node(Node *n);

static void to_rat(Rational r, Node *n) {
    if (n->type == N_INT) {
        rat_from_int(r, n->i);
    } else if (n->type == N_RAT) {
        rat_set(r, n->r);
    } else {
        rat_from_int(r, 0);
    }
}

static Node *rat_to_node(Rational r) {
    if (rat_is_int(r) && mpz_fits_slong_p(mpq_numref(r))) {
        return node_int(mpz_get_si(mpq_numref(r)));
    }
    return node_rat(r);
}

static int is_number(Node *n) {
    return n->type == N_INT || n->type == N_RAT;
}

static Node *simplify_func(Node *n) {
    Node *arg = simplify_node(n->func.arg);
    Node *r = rules_simplify_func(n->func.name, arg);
    if (r) {
        node_free(arg);
        return simplify_node(r);
    }
    return node_func(n->func.name, arg);
}

typedef struct { Rational coeff; Node *base; } Term;

static Node *make_coeff_times_base(Rational c, Node *base) {
    Node *coeff_node = rat_to_node(c);
    if (base->type == N_MUL) {
        int nb = base->list.n;
        Node **args = cleanup_alloc((nb + 1) * sizeof(Node *));
        args[0] = coeff_node;
        for (int k = 0; k < nb; k++)
            args[k + 1] = base->list.args[k];
        Node *r = node_alloc_raw();
        r->type = N_MUL;
        r->list.args = args;
        r->list.n = nb + 1;
        cleanup_free(base->list.args);
        node_unregister(base);
        cleanup_free(base);
        return r;
    }
    return node_mul(coeff_node, base);
}

/* terms 数组里嵌着 mpq_t；realloc 会搬动整块内存，必须同步改写
 * cleanup 登记表里的地址，否则错误路径会对旧地址二次 mpq_clear。 */
static Term *terms_grow(Term *terms, int n, int newn) {
    mpq_ptr *old = cleanup_alloc(n * sizeof(mpq_ptr));
    if (!old) error_throw("错误：内存不足");
    for (int i = 0; i < n; i++) old[i] = terms[i].coeff;
    Term *t = xrealloc(terms, newn * sizeof(Term));
    if (t != terms)
        for (int i = 0; i < n; i++)
            cleanup_rat_relocate(old[i], t[i].coeff);
    cleanup_free(old);
    return t;
}

static int term_compare_struct(const void *pa, const void *pb) {
    const Term *a = pa;
    const Term *b = pb;
    return node_compare_struct(a->base, b->base);
}

static int matrix_dims(Node *m, int *rows, int *cols) {
    if (m->type != N_MATRIX) return 0;
    if (m->list.n == 0) return 0;
    Node *r0 = m->list.args[0];
    if (r0->type != N_VECTOR) return 0;
    *rows = m->list.n;
    *cols = r0->list.n;
    for (int i = 1; i < *rows; i++) {
        if (m->list.args[i]->type != N_VECTOR) return 0;
        if (m->list.args[i]->list.n != *cols) return 0;
    }
    return 1;
}

static Node *simplify_add(Node *n) {
    int cap = n->list.n;
    Node **args = cleanup_alloc(cap * sizeof(Node *));
    int nargs = 0;
    for (int i = 0; i < n->list.n; i++) {
        Node *c = simplify_node(n->list.args[i]);
        if (c->type == N_ADD) {
            for (int k = 0; k < c->list.n; k++) {
                if (nargs == cap) {
                    cap *= 2;
                    Node **tmp = xrealloc(args, cap * sizeof(Node *));
                    if (!tmp) error_throw("错误：内存不足");
                    args = tmp;
                }
                args[nargs++] = c->list.args[k];
            }
            cleanup_free(c->list.args);
            node_unregister(c);
            cleanup_free(c);
        } else {
            if (nargs == cap) {
                cap *= 2;
                Node **tmp = xrealloc(args, cap * sizeof(Node *));
                if (!tmp) error_throw("错误：内存不足");
                args = tmp;
            }
            args[nargs++] = c;
        }
    }

    if (nargs > 0 && args[0]->type == N_VECTOR) {
        int n0 = args[0]->list.n;
        for (int i = 1; i < nargs; i++) {
            if (args[i]->type != N_VECTOR) {
                for (int j = 0; j < nargs; j++) node_free(args[j]);
                cleanup_free(args);
                error_throw("错误：向量不能与标量相加");
            }
            if (args[i]->list.n != n0) {
                for (int j = 0; j < nargs; j++) node_free(args[j]);
                cleanup_free(args);
                error_throw("错误：向量长度不匹配");
            }
        }
        Node **elems = cleanup_alloc(n0 * sizeof(Node *));
        for (int k = 0; k < n0; k++) {
            Node **terms = cleanup_alloc(nargs * sizeof(Node *));
            for (int i = 0; i < nargs; i++)
                terms[i] = node_clone(args[i]->list.args[k]);
            Node *sum = node_alloc_raw();
            sum->type = N_ADD;
            sum->list.args = terms;
            sum->list.n = nargs;
            elems[k] = simplify_node(sum);
        }
        for (int i = 0; i < nargs; i++) node_free(args[i]);
        cleanup_free(args);
        return node_vector(elems, n0);
    }

    if (nargs > 0 && args[0]->type == N_MATRIX) {
        int r0, c0;
        if (!matrix_dims(args[0], &r0, &c0)) {
            for (int j = 0; j < nargs; j++) node_free(args[j]);
            cleanup_free(args);
            error_throw("错误：矩阵尺寸不合法");
        }
        for (int i = 1; i < nargs; i++) {
            if (args[i]->type != N_MATRIX) {
                for (int j = 0; j < nargs; j++) node_free(args[j]);
                cleanup_free(args);
                error_throw("错误：矩阵不能与标量相加");
            }
            int r, c;
            if (!matrix_dims(args[i], &r, &c) || r != r0 || c != c0) {
                for (int j = 0; j < nargs; j++) node_free(args[j]);
                cleanup_free(args);
                error_throw("错误：矩阵尺寸不匹配");
            }
        }
        Node **newrows = cleanup_alloc(r0 * sizeof(Node *));
        for (int i = 0; i < r0; i++) {
            Node **elems = cleanup_alloc(c0 * sizeof(Node *));
            for (int j = 0; j < c0; j++) {
                Node **terms = cleanup_alloc(nargs * sizeof(Node *));
                for (int k = 0; k < nargs; k++)
                    terms[k] = node_clone(args[k]->list.args[i]->list.args[j]);
                Node *sum = node_alloc_raw();
                sum->type = N_ADD;
                sum->list.args = terms;
                sum->list.n = nargs;
                elems[j] = simplify_node(sum);
            }
            newrows[i] = node_vector(elems, c0);
        }
        for (int i = 0; i < nargs; i++) node_free(args[i]);
        cleanup_free(args);
        return node_matrix(newrows, r0);
    }

    Rational sum;
    rat_init(sum);
    rat_from_int(sum, 0);
    int hasnumeric = 0;
    int w = 0;
    for (int i = 0; i < nargs; i++) {
        if (is_number(args[i])) {
            Rational tmp;
            rat_init(tmp);
            to_rat(tmp, args[i]);
            rat_add(sum, sum, tmp);
            rat_clear(tmp);
            hasnumeric = 1;
            node_free(args[i]);
        } else {
            args[w++] = args[i];
        }
    }

    Term *terms = cleanup_alloc(w * sizeof(Term));
    int nterms = 0;
    for (int i = 0; i < w; i++) {
        Node *cur = args[i];
        Rational c;
        rat_init(c);
        rat_from_int(c, 1);
        Node *base;
        if (cur->type == N_MUL && cur->list.n >= 2
            && is_number(cur->list.args[0])) {
            Rational tmpc;
            rat_init(tmpc);
            to_rat(tmpc, cur->list.args[0]);
            rat_set(c, tmpc);
            rat_clear(tmpc);
            if (cur->list.n == 2) {
                base = node_clone(cur->list.args[1]);
            } else {
                Node **rest = cleanup_alloc((cur->list.n - 1) * sizeof(Node *));
                for (int k = 1; k < cur->list.n; k++)
                    rest[k - 1] = node_clone(cur->list.args[k]);
                Node *m = node_alloc_raw();
                m->type = N_MUL;
                m->list.args = rest;
                m->list.n = cur->list.n - 1;
                base = m;
            }
        } else {
            base = node_clone(cur);
        }
        rat_init(terms[nterms].coeff);
        rat_set(terms[nterms].coeff, c);
        rat_clear(c);
        terms[nterms].base = base;
        nterms++;
        node_free(cur);
    }
    cleanup_free(args);

    if (nterms > 1)
        qsort(terms, nterms, sizeof(Term), term_compare_struct);

    int out_nterms = 0;
    for (int i = 0; i < nterms; i++) {
        if (out_nterms > 0
            && node_same(terms[out_nterms - 1].base, terms[i].base)) {
            rat_add(terms[out_nterms - 1].coeff,
                    terms[out_nterms - 1].coeff, terms[i].coeff);
            rat_clear(terms[i].coeff);
            node_free(terms[i].base);
        } else {
            /* Term 里嵌着 mpq_t：浅拷贝搬家时登记项也必须跟着搬，
             * 否则新槽位 clear 掉 GMP 内存后，旧槽位的登记项还会在
             * cleanup_round 里再 clear 一次（double free）。 */
            cleanup_rat_move(terms[i].coeff, terms[out_nterms].coeff);
            terms[out_nterms] = terms[i];
            out_nterms++;
        }
    }
    nterms = out_nterms;

    int *sc_idx = cleanup_alloc(nterms * sizeof(int));
    int *sc_kind = cleanup_alloc(nterms * sizeof(int));
    Node **sc_arg = cleanup_alloc(nterms * sizeof(Node *));
    if (!sc_idx || !sc_kind || !sc_arg) {
        cleanup_free(sc_idx); cleanup_free(sc_kind); cleanup_free(sc_arg);
        error_throw("错误：内存不足");
    }
    int nsc = 0;
    for (int i = 0; i < nterms; i++) {
        int k;
        Node *u = rules_match_sincos_sq(terms[i].base, &k);
        if (u) {
            sc_idx[nsc] = i;
            sc_kind[nsc] = k;
            sc_arg[nsc] = u;
            nsc++;
        }
    }

    for (int i = 0; i < nsc; i++) {
        int ii = sc_idx[i];
        if (!rat_is_one(terms[ii].coeff)) continue;
        for (int j = i + 1; j < nsc; j++) {
            int jj = sc_idx[j];
            if (!rat_is_one(terms[jj].coeff)) continue;
            if (sc_kind[i] + sc_kind[j] == 3
                && node_same(sc_arg[i], sc_arg[j])) {
                rat_from_int(terms[ii].coeff, 0);
                rat_from_int(terms[jj].coeff, 0);
                Rational one;
                rat_init(one);
                rat_from_int(one, 1);
                rat_add(sum, sum, one);
                rat_clear(one);
                hasnumeric = 1;
                break;
            }
        }
    }

    for (int i = 0; i < nsc; i++) {
        int ii = sc_idx[i];
        for (int j = i + 1; j < nsc; j++) {
            int jj = sc_idx[j];
            if (sc_kind[i] == 2 && sc_kind[j] == 1
                && rat_is_one(terms[ii].coeff)
                && mpq_cmp_si(terms[jj].coeff, -1, 1) == 0) {
                if (node_same(sc_arg[i], sc_arg[j])) {
                    Node *two_u = node_mul(node_int(2),
                                            node_clone(sc_arg[i]));
                    Node *cos2u = node_func("cos", two_u);
                    rat_from_int(terms[ii].coeff, 0);
                    rat_from_int(terms[jj].coeff, 0);
                    terms = terms_grow(terms, nterms, nterms + 1);
                    rat_init(terms[nterms].coeff);
                    rat_from_int(terms[nterms].coeff, 1);
                    terms[nterms].base = cos2u;
                    nterms++;
                    break;
                }
            }
            if (sc_kind[i] == 1 && sc_kind[j] == 2
                && mpq_cmp_si(terms[ii].coeff, -1, 1) == 0
                && rat_is_one(terms[jj].coeff)) {
                if (node_same(sc_arg[i], sc_arg[j])) {
                    Node *two_u = node_mul(node_int(2),
                                            node_clone(sc_arg[i]));
                    Node *cos2u = node_func("cos", two_u);
                    rat_from_int(terms[ii].coeff, 0);
                    rat_from_int(terms[jj].coeff, 0);
                    terms = terms_grow(terms, nterms, nterms + 1);
                    rat_init(terms[nterms].coeff);
                    rat_from_int(terms[nterms].coeff, 1);
                    terms[nterms].base = cos2u;
                    nterms++;
                    break;
                }
            }
        }
    }
    cleanup_free(sc_idx);
    cleanup_free(sc_kind);
    cleanup_free(sc_arg);

    for (int i = 0; i < nterms; i++) {
        if (!rat_is_one(terms[i].coeff)) continue;
        Node *xi;
        if (!rules_is_log(terms[i].base, &xi)) continue;
        for (int j = i + 1; j < nterms; j++) {
            if (!rat_is_one(terms[j].coeff)) continue;
            Node *xj;
            if (!rules_is_log(terms[j].base, &xj)) continue;
            Node *xy = node_mul(node_clone(xi), node_clone(xj));
            Node *lx = node_func("log", xy);
            rat_from_int(terms[i].coeff, 0);
            rat_from_int(terms[j].coeff, 0);
            terms = terms_grow(terms, nterms, nterms + 1);
            rat_init(terms[nterms].coeff);
            rat_from_int(terms[nterms].coeff, 1);
            terms[nterms].base = lx;
            nterms++;
            break;
        }
    }

    for (int i = 0; i < nterms; i++) {
        if (!rat_is_one(terms[i].coeff)) continue;
        Node *xi;
        if (!rules_is_log(terms[i].base, &xi)) continue;
        for (int j = i + 1; j < nterms; j++) {
            if (mpq_cmp_si(terms[j].coeff, -1, 1) != 0) continue;
            Node *xj;
            if (!rules_is_log(terms[j].base, &xj)) continue;
            Node *inv = node_pow(node_clone(xj), node_int(-1));
            Node *xy = node_mul(node_clone(xi), inv);
            Node *lx = node_func("log", xy);
            rat_from_int(terms[i].coeff, 0);
            rat_from_int(terms[j].coeff, 0);
            terms = terms_grow(terms, nterms, nterms + 1);
            rat_init(terms[nterms].coeff);
            rat_from_int(terms[nterms].coeff, 1);
            terms[nterms].base = lx;
            nterms++;
            break;
        }
    }

    typedef struct { Rational coeff; Node *base; } TermSort;
    TermSort *sorted = cleanup_alloc(nterms * sizeof(TermSort));
    int ns = 0;
    for (int i = 0; i < nterms; i++) {
        if (rat_is_zero(terms[i].coeff)) {
            rat_clear(terms[i].coeff);
            node_free(terms[i].base);
            continue;
        }
        rat_init(sorted[ns].coeff);
        rat_set(sorted[ns].coeff, terms[i].coeff);
        sorted[ns].base = terms[i].base;
        ns++;
        rat_clear(terms[i].coeff);
    }
    cleanup_free(terms);

    /* 必须整体交换，不能 `sorted[j+1] = sorted[j]`：
     * TermSort 里嵌着 mpq_t，浅拷贝会让两个元素共用同一块 GMP 内存，
     * 之后逐个 rat_clear 就会 double free。 */
    for (int i = 1; i < ns; i++) {
        int j = i;
        while (j > 0 && node_compare(sorted[j - 1].base,
                                     sorted[j].base) > 0) {
            TermSort tmp = sorted[j];
            sorted[j] = sorted[j - 1];
            sorted[j - 1] = tmp;
            j--;
        }
    }

    Node **result = cleanup_alloc((ns + 1) * sizeof(Node *));
    int nres = 0;
    for (int i = 0; i < ns; i++) {
        if (rat_is_one(sorted[i].coeff)) {
            result[nres++] = sorted[i].base;
        } else {
            result[nres++] = make_coeff_times_base(sorted[i].coeff,
                                                    sorted[i].base);
        }
        rat_clear(sorted[i].coeff);
    }
    if (hasnumeric && !rat_is_zero(sum)) {
        result[nres++] = rat_to_node(sum);
    }
    rat_clear(sum);
    cleanup_free(sorted);

    if (nres == 0) { cleanup_free(result); return node_int(0); }
    if (nres == 1) { Node *only = result[0]; cleanup_free(result); return only; }
    Node *r = node_alloc_raw();
    r->type = N_ADD;
    r->list.args = result;
    r->list.n = nres;
    return r;
}

static Node *matrix_multiply(Node *a, Node *b) {
    int ar, ac, br, bc;
    if (!matrix_dims(a, &ar, &ac) || !matrix_dims(b, &br, &bc)) {
        return NULL;
    }
    if (ac != br) {
        error_throw("错误：矩阵乘法内维不匹配（%d != %d）", ac, br);
    }
    Node **newrows = cleanup_alloc(ar * sizeof(Node *));
    for (int i = 0; i < ar; i++) {
        Node **elems = cleanup_alloc(bc * sizeof(Node *));
        for (int j = 0; j < bc; j++) {
            Node **terms = cleanup_alloc(ac * sizeof(Node *));
            for (int k = 0; k < ac; k++) {
                terms[k] = node_mul(
                    node_clone(a->list.args[i]->list.args[k]),
                    node_clone(b->list.args[k]->list.args[j]));
            }
            Node *sum = node_alloc_raw();
            sum->type = N_ADD;
            sum->list.args = terms;
            sum->list.n = ac;
            elems[j] = simplify_node(sum);
        }
        newrows[i] = node_vector(elems, bc);
    }
    return node_matrix(newrows, ar);
}

static Node *simplify_mul(Node *n) {
    int cap = n->list.n;
    Node **args = cleanup_alloc(cap * sizeof(Node *));
    int nargs = 0;
    for (int i = 0; i < n->list.n; i++) {
        Node *c = simplify_node(n->list.args[i]);
        if (c->type == N_MUL) {
            for (int k = 0; k < c->list.n; k++) {
                if (nargs == cap) {
                    cap *= 2;
                    Node **tmp = xrealloc(args, cap * sizeof(Node *));
                    if (!tmp) error_throw("错误：内存不足");
                    args = tmp;
                }
                args[nargs++] = c->list.args[k];
            }
            cleanup_free(c->list.args);
            node_unregister(c);
            cleanup_free(c);
        } else {
            if (nargs == cap) {
                cap *= 2;
                Node **tmp = xrealloc(args, cap * sizeof(Node *));
                if (!tmp) error_throw("错误：内存不足");
                args = tmp;
            }
            args[nargs++] = c;
        }
    }

    {
        int vec_idx = -1, mat_idx = -1;
        int vec_count = 0, mat_count = 0;
        for (int i = 0; i < nargs; i++) {
            if (args[i]->type == N_VECTOR) { vec_count++; vec_idx = i; }
            if (args[i]->type == N_MATRIX) { mat_count++; mat_idx = i; }
        }

        if (vec_count == 1 && mat_count == 0) {
            Rational prod;
            rat_init(prod);
            rat_from_int(prod, 1);
            int bad = 0;
            for (int i = 0; i < nargs; i++) {
                if (i == vec_idx) continue;
                if (!is_number(args[i])) { bad = 1; break; }
                Rational tmp;
                rat_init(tmp);
                to_rat(tmp, args[i]);
                rat_mul(prod, prod, tmp);
                rat_clear(tmp);
            }
            if (!bad) {
                Node *v = args[vec_idx];
                int vn = v->list.n;
                Node **elems = cleanup_alloc(vn * sizeof(Node *));
                for (int k = 0; k < vn; k++) {
                    Node *term = node_mul(rat_to_node(prod),
                                          node_clone(v->list.args[k]));
                    elems[k] = simplify_node(term);
                }
                rat_clear(prod);
                for (int i = 0; i < nargs; i++) node_free(args[i]);
                cleanup_free(args);
                return node_vector(elems, vn);
            }
            rat_clear(prod);
        }

        if (mat_count == 1 && vec_count == 0) {
            Rational prod;
            rat_init(prod);
            rat_from_int(prod, 1);
            int bad = 0;
            for (int i = 0; i < nargs; i++) {
                if (i == mat_idx) continue;
                if (!is_number(args[i])) { bad = 1; break; }
                Rational tmp;
                rat_init(tmp);
                to_rat(tmp, args[i]);
                rat_mul(prod, prod, tmp);
                rat_clear(tmp);
            }
            if (!bad) {
                Node *m = args[mat_idx];
                int mr, mc;
                if (!matrix_dims(m, &mr, &mc)) {
                    rat_clear(prod);
                    for (int i = 0; i < nargs; i++) node_free(args[i]);
                    cleanup_free(args);
                    error_throw("错误：矩阵尺寸不合法");
                }
                Node **newrows = cleanup_alloc(mr * sizeof(Node *));
                for (int i = 0; i < mr; i++) {
                    Node **elems = cleanup_alloc(mc * sizeof(Node *));
                    for (int j = 0; j < mc; j++) {
                        Node *term = node_mul(
                            rat_to_node(prod),
                            node_clone(m->list.args[i]->list.args[j]));
                        elems[j] = simplify_node(term);
                    }
                    newrows[i] = node_vector(elems, mc);
                }
                rat_clear(prod);
                for (int i = 0; i < nargs; i++) node_free(args[i]);
                cleanup_free(args);
                return node_matrix(newrows, mr);
            }
            rat_clear(prod);
        }

        if (mat_count == 2 && nargs == 2) {
            Node *a = args[0];
            Node *b = args[1];
            Node *r = matrix_multiply(a, b);
            for (int i = 0; i < nargs; i++) node_free(args[i]);
            cleanup_free(args);
            return r;
        }

        if (vec_count > 1 || mat_count > 1) {
            for (int i = 0; i < nargs; i++) node_free(args[i]);
            cleanup_free(args);
            error_throw("错误：向量/矩阵不能这样相乘");
        }
    }

    if (nargs == 2) {
        int neg_idx = -1, add_idx = -1;
        for (int i = 0; i < nargs; i++) {
            if (args[i]->type == N_INT && args[i]->i == -1) neg_idx = i;
            if (args[i]->type == N_ADD) add_idx = i;
        }
        if (neg_idx >= 0 && add_idx >= 0) {
            Node *add = args[add_idx];
            Node **terms = cleanup_alloc(add->list.n * sizeof(Node *));
            for (int k = 0; k < add->list.n; k++)
                terms[k] = node_neg(node_clone(add->list.args[k]));
            Node *sum = node_alloc_raw();
            sum->type = N_ADD;
            sum->list.args = terms;
            sum->list.n = add->list.n;
            for (int i = 0; i < nargs; i++) node_free(args[i]);
            cleanup_free(args);
            return simplify_node(sum);
        }
    }

    for (int i = 0; i < nargs; i++) {
        if (is_number(args[i])) {
            Rational tmp;
            rat_init(tmp);
            to_rat(tmp, args[i]);
            int is_z = rat_is_zero(tmp);
            rat_clear(tmp);
            if (is_z) {
                for (int j = 0; j < nargs; j++) node_free(args[j]);
                cleanup_free(args);
                return node_int(0);
            }
        }
    }

    Rational prod;
    rat_init(prod);
    rat_from_int(prod, 1);
    int hasnumeric = 0;
    int w = 0;
    for (int i = 0; i < nargs; i++) {
        if (is_number(args[i])) {
            Rational tmp;
            rat_init(tmp);
            to_rat(tmp, args[i]);
            rat_mul(prod, prod, tmp);
            rat_clear(tmp);
            hasnumeric = 1;
            node_free(args[i]);
        } else {
            args[w++] = args[i];
        }
    }
    (void)hasnumeric;

    typedef struct { Node *base; Node *exp; } Factor;
    Factor *factors = cleanup_alloc(w * sizeof(Factor));
    int nf = 0;
    for (int i = 0; i < w; i++) {
        Node *cur = args[i];
        if (cur->type == N_POW) {
            factors[nf].base = cur->pow.base;
            factors[nf].exp = cur->pow.exp;
            nf++;
            node_unregister(cur);
            cleanup_free(cur);
        } else {
            factors[nf].base = cur;
            factors[nf].exp = node_int(1);
            nf++;
        }
    }
    cleanup_free(args);

    int *used = cleanup_calloc(nf, sizeof(int));
    Factor *merged = cleanup_alloc(nf * sizeof(Factor));
    int nm = 0;
    for (int i = 0; i < nf; i++) {
        if (used[i]) continue;
        Node *b = factors[i].base;
        Node *e = factors[i].exp;
        for (int j = i + 1; j < nf; j++) {
            if (used[j]) continue;
            if (node_same(b, factors[j].base)) {
                e = node_add(e, factors[j].exp);
                used[j] = 1;
                node_free(factors[j].base);
            }
        }
        merged[nm].base = b;
        merged[nm].exp = simplify_node(e);
        nm++;
        used[i] = 1;
    }
    cleanup_free(used);
    cleanup_free(factors);

    if (!rat_is_zero(prod)) {
        Node **bases = cleanup_alloc(nm * sizeof(Node *));
        for (int i = 0; i < nm; i++) bases[i] = merged[i].base;
        Node *u;
        if (rules_match_sincos_pair(bases, nm, &u)) {
            Node *two_u = node_mul(node_int(2), node_clone(u));
            Node *sin2u = node_func("sin", two_u);
            Rational half;
            rat_init(half);
            Rational two;
            rat_init(two);
            rat_from_int(two, 2);
            rat_div(half, prod, two);
            rat_clear(two);
            Node *result;
            if (rat_is_one(half)) {
                result = sin2u;
            } else {
                result = node_mul(rat_to_node(half), sin2u);
            }
            rat_clear(half);
            for (int i = 0; i < nm; i++) {
                node_free(merged[i].base);
                node_free(merged[i].exp);
            }
            cleanup_free(bases);
            cleanup_free(merged);
            rat_clear(prod);
            return result;
        }
        cleanup_free(bases);
    }

    if (nm == 1 && rat_is_int(prod) && !rat_is_one(prod)) {
        Node *x;
        if (rules_is_log(merged[0].base, &x)
            && merged[0].exp->type == N_INT && merged[0].exp->i == 1) {
            long p = mpz_get_si(mpq_numref(prod));
            Node *xn = node_pow(node_clone(x), node_int(p));
            Node *lxn = node_func("log", xn);
            node_free(merged[0].base);
            node_free(merged[0].exp);
            cleanup_free(merged);
            rat_clear(prod);
            return simplify_node(lxn);
        }
    }

    for (int i = 1; i < nm; i++) {
        Factor key = merged[i];
        int j = i - 1;
        while (j >= 0 && node_compare(merged[j].base, key.base) > 0) {
            merged[j + 1] = merged[j];
            j--;
        }
        merged[j + 1] = key;
    }

    Node **result = cleanup_alloc((nm + 1) * sizeof(Node *));
    int nres = 0;

    for (int i = 0; i < nm; i++) {
        if (merged[i].exp->type == N_INT && merged[i].exp->i == 0) {
            node_free(merged[i].base);
            node_free(merged[i].exp);
            continue;
        }
        if (merged[i].base->type == N_CONST
            && strcmp(merged[i].base->name, "i") == 0
            && merged[i].exp->type == N_INT) {
            long long e = merged[i].exp->i;
            long long r = ((e % 4) + 4) % 4;
            node_free(merged[i].base);
            node_free(merged[i].exp);
            if (r == 0) {
                /* i^0 = 1 */
            } else if (r == 1) {
                result[nres++] = node_const("i");
            } else if (r == 2) {
                Rational m1;
                rat_init(m1);
                rat_from_int(m1, -1);
                rat_mul(prod, prod, m1);
                rat_clear(m1);
            } else {
                Rational m1;
                rat_init(m1);
                rat_from_int(m1, -1);
                rat_mul(prod, prod, m1);
                rat_clear(m1);
                result[nres++] = node_const("i");
            }
            continue;
        }
        if (merged[i].exp->type == N_INT && merged[i].exp->i == 1) {
            result[nres++] = merged[i].base;
            node_free(merged[i].exp);
        } else {
            Node *pw = node_pow(merged[i].base, merged[i].exp);
            result[nres++] = simplify_node(pw);
        }
    }
    cleanup_free(merged);

    if (!rat_is_one(prod)) {
        if (rat_is_zero(prod)) {
            for (int i = 0; i < nres; i++) node_free(result[i]);
            cleanup_free(result);
            rat_clear(prod);
            return node_int(0);
        }
        Node **new_result = cleanup_alloc((nres + 1) * sizeof(Node *));
        new_result[0] = rat_to_node(prod);
        for (int i = 0; i < nres; i++) new_result[i + 1] = result[i];
        cleanup_free(result);
        result = new_result;
        nres++;
    }
    rat_clear(prod);

    if (nres == 0) { cleanup_free(result); return node_int(1); }
    if (nres == 1) { Node *only = result[0]; cleanup_free(result); return only; }
    Node *r = node_alloc_raw();
    r->type = N_MUL;
    r->list.args = result;
    r->list.n = nres;
    return r;
}

static Node *simplify_pow(Node *n) {
    Node *base = simplify_node(n->pow.base);
    Node *exp  = simplify_node(n->pow.exp);

    if (base->type == N_CONST && strcmp(base->name, "i") == 0
        && exp->type == N_INT) {
        long long e = exp->i;
        long long r = ((e % 4) + 4) % 4;
        node_free(base);
        node_free(exp);
        switch (r) {
            case 0: return node_int(1);
            case 1: return node_const("i");
            case 2: return node_int(-1);
            default: return node_mul(node_int(-1), node_const("i"));
        }
    }

    if (base->type == N_MUL && exp->type == N_INT) {
        int na = base->list.n;
        Node **args = cleanup_alloc(na * sizeof(Node *));
        for (int i = 0; i < na; i++)
            args[i] = node_pow(node_clone(base->list.args[i]), node_int(exp->i));
        Node *r = node_alloc_raw();
        r->type = N_MUL;
        r->list.args = args;
        r->list.n = na;
        node_free(base);
        node_free(exp);
        return simplify_node(r);
    }

    if (base->type == N_POW) {
        Node *inner_exp = base->pow.exp;
        Node *inner_base = base->pow.base;
        if ((inner_exp->type == N_INT || inner_exp->type == N_RAT)
            && (exp->type == N_INT || exp->type == N_RAT)) {
            Node *new_exp = node_mul(node_clone(inner_exp), node_clone(exp));
            Node *r = node_pow(node_clone(inner_base), new_exp);
            node_free(base);
            node_free(exp);
            return simplify_node(r);
        }
    }

    if (is_number(base) && is_number(exp)) {
        Rational b, e, res;
        rat_init(b); rat_init(e); rat_init(res);
        to_rat(b, base);
        to_rat(e, exp);
        if (rat_is_int(e)) {
            long ev;
            if (!mpz_fits_slong_p(mpq_numref(e))) {
                rat_clear(b); rat_clear(e); rat_clear(res);
                Node *r = node_alloc_raw();
                r->type = N_POW;
                r->pow.base = base;
                r->pow.exp = exp;
                return r;
            }
            ev = mpz_get_si(mpq_numref(e));
            rat_pow(res, b, ev);
            node_free(base);
            node_free(exp);
            Node *out = rat_to_node(res);
            rat_clear(b); rat_clear(e); rat_clear(res);
            return out;
        }
        rat_clear(b); rat_clear(e); rat_clear(res);
        Node *r = node_alloc_raw();
        r->type = N_POW;
        r->pow.base = base;
        r->pow.exp = exp;
        return r;
    }

    if (is_number(exp)) {
        Rational e;
        rat_init(e);
        to_rat(e, exp);
        int is_zero_e = rat_is_zero(e);
        int is_one_e = rat_is_one(e);
        rat_clear(e);
        if (is_zero_e) {
            node_free(base); node_free(exp);
            return node_int(1);
        }
        if (is_one_e) {
            node_free(exp);
            return base;
        }
    }

    Node *r = node_alloc_raw();
    r->type = N_POW;
    r->pow.base = base;
    r->pow.exp = exp;
    return r;
}

static Node *simplify_node(Node *n) {
    if (++g_simplify_steps > SIMPLIFY_MAX_STEPS) {
        error_throw("错误：化简步数超限（超过 %d 步）", SIMPLIFY_MAX_STEPS);
    }
    switch (n->type) {
        case N_INT: return node_int(n->i);
        case N_RAT: return node_rat(n->r);
        case N_REAL: return node_real(n->d);
        case N_SYM: return node_sym(n->name);
        case N_CONST: return node_const(n->name);
        case N_FUNC: return simplify_func(n);
        case N_ADD: return simplify_add(n);
        case N_MUL: return simplify_mul(n);
        case N_POW: return simplify_pow(n);
        case N_VECTOR: {
            Node **elems = cleanup_alloc(n->list.n * sizeof(Node *));
            for (int i = 0; i < n->list.n; i++)
                elems[i] = simplify_node(n->list.args[i]);
            return node_vector(elems, n->list.n);
        }
        case N_MATRIX: {
            Node **rows = cleanup_alloc(n->list.n * sizeof(Node *));
            for (int i = 0; i < n->list.n; i++)
                rows[i] = simplify_node(n->list.args[i]);
            return node_matrix(rows, n->list.n);
        }
        case N_EQ: {
            Node *lhs = simplify_node(n->eq.lhs);
            Node *rhs = simplify_node(n->eq.rhs);
            return node_eq(lhs, rhs);
        }
        case N_CALL: {
            Node **args = cleanup_alloc(n->call.n * sizeof(Node *));
            for (int i = 0; i < n->call.n; i++)
                args[i] = simplify_node(n->call.args[i]);
            return node_call(n->call.fname, args, n->call.n);
        }
        case N_FUNC_DEF: {
            Node *n2 = node_alloc_raw();
            n2->type = N_FUNC_DEF;
            n2->funcdef.name = cleanup_strdup(n->funcdef.name);
            n2->funcdef.nparams = n->funcdef.nparams;
            n2->funcdef.params = cleanup_alloc(n->funcdef.nparams * sizeof(char *));
            for (int i = 0; i < n->funcdef.nparams; i++)
                n2->funcdef.params[i] = cleanup_strdup(n->funcdef.params[i]);
            n2->funcdef.body = node_clone(n->funcdef.body);
            return n2;
        }
    }
    return NULL;
}

Node *simplify(Node *n) {
    Node *r = simplify_node(n);
    node_free(n);
    return r;
}