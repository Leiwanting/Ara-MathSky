/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* node.c - 节点的构造与释放 */
#include <stdlib.h>
#include <string.h>
#include "node.h"
#include "error.h"
#include "cleanup.h"

Node *node_int(long long v) {
    Node *n = node_alloc_raw();
    n->type = N_INT;
    n->i = v;
    return n;
}

Node *node_rat(Rational r) {
    Node *n = node_alloc_raw();
    n->type = N_RAT;
    mpq_init(n->r);
    mpq_set(n->r, r);
    return n;
}

Node *node_rat_si(long p, long q) {
    Node *n = node_alloc_raw();
    n->type = N_RAT;
    mpq_init(n->r);
    if (q == 0) {
        mpq_clear(n->r);
        node_unregister(n);
        cleanup_free(n);
        error_throw("错误：除以 0");
    }
    unsigned long uq = q < 0
        ? (unsigned long)(-(q + 1)) + 1UL
        : (unsigned long)q;
    mpq_set_si(n->r, p, uq);
    if (q < 0) mpq_neg(n->r, n->r);
    mpq_canonicalize(n->r);
    return n;
}

Node *node_real(double d) {
    Node *n = node_alloc_raw();
    n->type = N_REAL;
    n->d = d;
    return n;
}

Node *node_sym(const char *name) {
    Node *n = node_alloc_raw();
    n->type = N_SYM;
    n->name = strdup(name);
    return n;
}

Node *node_const(const char *name) {
    Node *n = node_alloc_raw();
    n->type = N_CONST;
    n->name = strdup(name);
    return n;
}

Node *node_func(const char *name, Node *arg) {
    Node *n = node_alloc_raw();
    n->type = N_FUNC;
    n->func.name = strdup(name);
    n->func.arg = arg;
    return n;
}

static Node *node_list(NodeType type, Node **args, int n) {
    Node *node = node_alloc_raw();
    node->type = type;
    node->list.args = args;
    node->list.n = n;
    return node;
}

Node *node_add(Node *a, Node *b) {
    Node **args = malloc(2 * sizeof(Node *));
    args[0] = a; args[1] = b;
    return node_list(N_ADD, args, 2);
}

Node *node_mul(Node *a, Node *b) {
    Node **args = malloc(2 * sizeof(Node *));
    args[0] = a; args[1] = b;
    return node_list(N_MUL, args, 2);
}

Node *node_pow(Node *base, Node *exp) {
    Node *n = node_alloc_raw();
    n->type = N_POW;
    n->pow.base = base;
    n->pow.exp = exp;
    return n;
}

Node *node_neg(Node *a) { return node_mul(node_int(-1), a); }

Node *node_eq(Node *lhs, Node *rhs) {
    Node *n = node_alloc_raw();
    n->type = N_EQ;
    n->eq.lhs = lhs;
    n->eq.rhs = rhs;
    return n;
}

Node *node_call(const char *fname, Node **args, int n) {
    Node *node = node_alloc_raw();
    node->type = N_CALL;
    node->call.fname = strdup(fname);
    node->call.args = args;
    node->call.n = n;
    return node;
}

Node *node_vector(Node **elems, int n) {
    Node *node = node_alloc_raw();
    node->type = N_VECTOR;
    node->list.args = elems;
    node->list.n = n;
    return node;
}

Node *node_matrix(Node **rows, int n) {
    Node *node = node_alloc_raw();
    node->type = N_MATRIX;
    node->list.args = rows;
    node->list.n = n;
    return node;
}

Node *node_clone(Node *n) {
    if (!n) return NULL;
    switch (n->type) {
        case N_INT: return node_int(n->i);
        case N_RAT: return node_rat(n->r);
        case N_REAL: return node_real(n->d);
        case N_SYM: return node_sym(n->name);
        case N_CONST: return node_const(n->name);
        case N_FUNC: return node_func(n->func.name, node_clone(n->func.arg));
        case N_ADD:
        case N_MUL:
        case N_VECTOR:
        case N_MATRIX: {
            Node **args = malloc(n->list.n * sizeof(Node *));
            for (int i = 0; i < n->list.n; i++)
                args[i] = node_clone(n->list.args[i]);
            Node *r = node_alloc_raw();
            r->type = n->type;
            r->list.args = args;
            r->list.n = n->list.n;
            return r;
        }
        case N_POW:
            return node_pow(node_clone(n->pow.base), node_clone(n->pow.exp));
        case N_EQ:
            return node_eq(node_clone(n->eq.lhs), node_clone(n->eq.rhs));
        case N_CALL: {
            Node **args = malloc(n->call.n * sizeof(Node *));
            for (int i = 0; i < n->call.n; i++)
                args[i] = node_clone(n->call.args[i]);
            return node_call(n->call.fname, args, n->call.n);
        }
        case N_FUNC_DEF: {
            char **params = malloc(n->funcdef.nparams * sizeof(char *));
            for (int i = 0; i < n->funcdef.nparams; i++)
                params[i] = strdup(n->funcdef.params[i]);
            Node *r = node_alloc_raw();
            r->type = N_FUNC_DEF;
            r->funcdef.name = strdup(n->funcdef.name);
            r->funcdef.params = params;
            r->funcdef.nparams = n->funcdef.nparams;
            r->funcdef.body = node_clone(n->funcdef.body);
            return r;
        }
    }
    return NULL;
}

void node_dispose_shallow(Node *n) {
    if (!n) return;
    switch (n->type) {
        case N_INT:
        case N_REAL:
            break;
        case N_RAT:
            mpq_clear(n->r);
            break;
        case N_SYM:
        case N_CONST:
            cleanup_free(n->name);
            break;
        case N_FUNC:
            cleanup_free(n->func.name);
            break;
        case N_ADD:
        case N_MUL:
        case N_VECTOR:
        case N_MATRIX:
            cleanup_free(n->list.args);
            break;
        case N_POW:
        case N_EQ:
            break;
        case N_CALL:
            cleanup_free(n->call.fname);
            cleanup_free(n->call.args);
            break;
        case N_FUNC_DEF:
            cleanup_free(n->funcdef.name);
            for (int i = 0; i < n->funcdef.nparams; i++)
                cleanup_free(n->funcdef.params[i]);
            cleanup_free(n->funcdef.params);
            break;
    }
    cleanup_free(n);
}

void node_free(Node *n) {
    if (!n) return;
    node_unregister(n);
    switch (n->type) {
        case N_INT:
        case N_REAL:
            break;
        case N_RAT:
            mpq_clear(n->r);
            break;
        case N_SYM:
        case N_CONST:
            cleanup_free(n->name);
            break;
        case N_FUNC:
            cleanup_free(n->func.name);
            node_free(n->func.arg);
            break;
        case N_ADD:
        case N_MUL:
        case N_VECTOR:
        case N_MATRIX:
            for (int i = 0; i < n->list.n; i++)
                node_free(n->list.args[i]);
            cleanup_free(n->list.args);
            break;
        case N_POW:
            node_free(n->pow.base);
            node_free(n->pow.exp);
            break;
        case N_EQ:
            node_free(n->eq.lhs);
            node_free(n->eq.rhs);
            break;
        case N_CALL:
            cleanup_free(n->call.fname);
            for (int i = 0; i < n->call.n; i++)
                node_free(n->call.args[i]);
            cleanup_free(n->call.args);
            break;
        case N_FUNC_DEF:
            cleanup_free(n->funcdef.name);
            for (int i = 0; i < n->funcdef.nparams; i++)
                cleanup_free(n->funcdef.params[i]);
            cleanup_free(n->funcdef.params);
            node_free(n->funcdef.body);
            break;
    }
    cleanup_free(n);
}

int node_same(Node *a, Node *b) {
    if (!a || !b) return 0;
    if (a->type != b->type) return 0;
    switch (a->type) {
        case N_INT: return a->i == b->i;
        case N_RAT: return mpq_cmp(a->r, b->r) == 0;
        case N_REAL: return a->d == b->d;
        case N_SYM: return strcmp(a->name, b->name) == 0;
        case N_CONST: return strcmp(a->name, b->name) == 0;
        case N_FUNC:
            return strcmp(a->func.name, b->func.name) == 0
                && node_same(a->func.arg, b->func.arg);
        case N_ADD:
        case N_MUL:
        case N_VECTOR:
        case N_MATRIX:
            if (a->list.n != b->list.n) return 0;
            for (int i = 0; i < a->list.n; i++)
                if (!node_same(a->list.args[i], b->list.args[i])) return 0;
            return 1;
        case N_POW:
            return node_same(a->pow.base, b->pow.base)
                && node_same(a->pow.exp, b->pow.exp);
        case N_EQ:
            return node_same(a->eq.lhs, b->eq.lhs)
                && node_same(a->eq.rhs, b->eq.rhs);
        case N_CALL:
            if (strcmp(a->call.fname, b->call.fname) != 0) return 0;
            if (a->call.n != b->call.n) return 0;
            for (int i = 0; i < a->call.n; i++)
                if (!node_same(a->call.args[i], b->call.args[i])) return 0;
            return 1;
        case N_FUNC_DEF:
            if (strcmp(a->funcdef.name, b->funcdef.name) != 0) return 0;
            if (a->funcdef.nparams != b->funcdef.nparams) return 0;
            for (int i = 0; i < a->funcdef.nparams; i++)
                if (strcmp(a->funcdef.params[i], b->funcdef.params[i]) != 0)
                    return 0;
            return node_same(a->funcdef.body, b->funcdef.body);
    }
    return 0;
}

int node_compare_struct(Node *a, Node *b) {
    if (!a || !b) return a ? 1 : (b ? -1 : 0);
    if (a->type != b->type) return a->type - b->type;
    switch (a->type) {
        case N_INT:
            return (a->i > b->i) - (a->i < b->i);
        case N_RAT:
            return mpq_cmp(a->r, b->r);
        case N_REAL:
            return (a->d > b->d) - (a->d < b->d);
        case N_SYM:
        case N_CONST:
            return strcmp(a->name, b->name);
        case N_FUNC: {
            int c = strcmp(a->func.name, b->func.name);
            if (c) return c;
            return node_compare_struct(a->func.arg, b->func.arg);
        }
        case N_ADD:
        case N_MUL:
        case N_VECTOR:
        case N_MATRIX: {
            if (a->list.n != b->list.n)
                return a->list.n - b->list.n;
            for (int i = 0; i < a->list.n; i++) {
                int c = node_compare_struct(a->list.args[i], b->list.args[i]);
                if (c) return c;
            }
            return 0;
        }
        case N_POW: {
            int c = node_compare_struct(a->pow.base, b->pow.base);
            if (c) return c;
            return node_compare_struct(a->pow.exp, b->pow.exp);
        }
        case N_EQ: {
            int c = node_compare_struct(a->eq.lhs, b->eq.lhs);
            if (c) return c;
            return node_compare_struct(a->eq.rhs, b->eq.rhs);
        }
        case N_CALL: {
            int c = strcmp(a->call.fname, b->call.fname);
            if (c) return c;
            if (a->call.n != b->call.n) return a->call.n - b->call.n;
            for (int i = 0; i < a->call.n; i++) {
                c = node_compare_struct(a->call.args[i], b->call.args[i]);
                if (c) return c;
            }
            return 0;
        }
        case N_FUNC_DEF:
            return strcmp(a->funcdef.name, b->funcdef.name);
    }
    return 0;
}

int node_is_zero(Node *n) {
    if (!n) return 0;
    if (n->type == N_INT && n->i == 0) return 1;
    if (n->type == N_RAT && mpq_sgn(n->r) == 0) return 1;
    if (n->type == N_REAL && n->d == 0.0) return 1;
    return 0;
}

int node_is_one(Node *n) {
    if (!n) return 0;
    if (n->type == N_INT && n->i == 1) return 1;
    if (n->type == N_RAT && mpq_cmp_ui(n->r, 1, 1) == 0) return 1;
    if (n->type == N_REAL && n->d == 1.0) return 1;
    return 0;
}

static const char *builtin_funcs[] = {
    "sin", "cos", "tan",
    "asin", "acos", "atan",
    "sinh", "cosh", "tanh",
    "sqrt", "exp", "log", "ln", "abs", "sign",
    NULL
};

int is_builtin_func(const char *name) {
    for (int i = 0; builtin_funcs[i]; i++)
        if (strcmp(builtin_funcs[i], name) == 0) return 1;
    return 0;
}

static const char *builtin_consts[] = { "pi", "e", "i", NULL };

int is_builtin_const(const char *name) {
    for (int i = 0; builtin_consts[i]; i++)
        if (strcmp(builtin_consts[i], name) == 0) return 1;
    return 0;
}