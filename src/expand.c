/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* expand.c - 多项式展开 */
#include <stdlib.h>
#include <string.h>
#include "expand.h"
#include "error.h"

#include "cleanup.h"
#define EXPAND_MAX_POW 50

static void flatten_add_rec(Node *n, Node ***arr, int *count, int *cap) {
    if (n->type == N_ADD) {
        for (int i = 0; i < n->list.n; i++)
            flatten_add_rec(n->list.args[i], arr, count, cap);
    } else {
        if (*count == *cap) {
            *cap = *cap ? *cap * 2 : 8;
            Node **tmp = xrealloc(*arr, *cap * sizeof(Node *));
            if (!tmp) error_throw("错误：内存不足");
            *arr = tmp;
        }
        (*arr)[(*count)++] = n;
    }
}

static Node **flatten_add(Node *n, int *count) {
    Node **arr = NULL;
    int c = 0, cap = 0;
    flatten_add_rec(n, &arr, &c, &cap);
    *count = c;
    return arr;
}

static Node *mul_expand(Node *a, Node *b) {
    int na, nb;
    Node **as = flatten_add(a, &na);
    Node **bs = flatten_add(b, &nb);

    Node **terms = cleanup_alloc(na * nb * sizeof(Node *));
    int k = 0;
    for (int i = 0; i < na; i++) {
        for (int j = 0; j < nb; j++) {
            terms[k++] = node_mul(node_clone(as[i]), node_clone(bs[j]));
        }
    }
    cleanup_free(as);
    cleanup_free(bs);

    if (k == 1) {
        Node *r = terms[0];
        cleanup_free(terms);
        return r;
    }
    Node *r = node_alloc_raw();
    r->type = N_ADD;
    r->list.args = terms;
    r->list.n = k;
    return r;
}

Node *expand(Node *n) {
    if (!n) return NULL;
    switch (n->type) {
        case N_INT: return node_int(n->i);
        case N_RAT: return node_rat(n->r);
        case N_REAL: return node_real(n->d);
        case N_SYM: return node_sym(n->name);
        case N_CONST: return node_const(n->name);
        case N_VECTOR: {
            Node **elems = cleanup_alloc(n->list.n * sizeof(Node *));
            for (int i = 0; i < n->list.n; i++)
                elems[i] = expand(n->list.args[i]);
            return node_vector(elems, n->list.n);
        }
        case N_MATRIX: {
            Node **rows = cleanup_alloc(n->list.n * sizeof(Node *));
            for (int i = 0; i < n->list.n; i++)
                rows[i] = expand(n->list.args[i]);
            return node_matrix(rows, n->list.n);
        }
        case N_FUNC:
            return node_func(n->func.name, expand(n->func.arg));
        case N_ADD: {
            Node **args = cleanup_alloc(n->list.n * sizeof(Node *));
            for (int i = 0; i < n->list.n; i++)
                args[i] = expand(n->list.args[i]);
            Node *r = node_alloc_raw();
            r->type = N_ADD;
            r->list.args = args;
            r->list.n = n->list.n;
            return r;
        }
        case N_MUL: {
            Node *acc = expand(n->list.args[0]);
            for (int i = 1; i < n->list.n; i++) {
                Node *next = expand(n->list.args[i]);
                Node *tmp = mul_expand(acc, next);
                node_free(acc);
                node_free(next);
                acc = tmp;
            }
            return acc;
        }
        case N_POW: {
            Node *base = expand(n->pow.base);
            Node *exp = n->pow.exp;
            if (exp->type == N_INT && exp->i > 0 && exp->i <= EXPAND_MAX_POW) {
                long long k = exp->i;
                Node *acc = node_clone(base);
                for (long long i = 1; i < k; i++) {
                    Node *tmp = mul_expand(acc, base);
                    node_free(acc);
                    acc = tmp;
                }
                node_free(base);
                return acc;
            }
            Node *r = node_alloc_raw();
            r->type = N_POW;
            r->pow.base = base;
            r->pow.exp = node_clone(exp);
            return r;
        }
        case N_EQ:
            return node_eq(expand(n->eq.lhs), expand(n->eq.rhs));
        case N_CALL: {
            Node **args = cleanup_alloc(n->call.n * sizeof(Node *));
            for (int i = 0; i < n->call.n; i++)
                args[i] = expand(n->call.args[i]);
            return node_call(n->call.fname, args, n->call.n);
        }
        case N_FUNC_DEF:
            return NULL;
    }
    return NULL;
}