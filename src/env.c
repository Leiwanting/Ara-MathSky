/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* env.c - 变量环境实现 */
#include <stdlib.h>
#include <string.h>
#include "env.h"
#include "cleanup.h"

Env *env_new(void) {
    Env *e = malloc(sizeof(Env));
    e->head = NULL;
    return e;
}

void env_free(Env *e) {
    if (!e) return;
    Binding *b = e->head;
    while (b) {
        Binding *next = b->next;
        free(b->name);
        node_free(b->value);
        free(b);
        b = next;
    }
    free(e);
}

void env_set(Env *e, const char *name, Node *value) {
    Binding *b = e->head;
    while (b) {
        if (strcmp(b->name, name) == 0) {
            node_free(b->value);
            b->value = value;
            return;
        }
        b = b->next;
    }
    Binding *nb = malloc(sizeof(Binding));
    nb->name = strdup(name);
    nb->value = value;
    nb->next = e->head;
    e->head = nb;
}

Node *env_get(Env *e, const char *name) {
    Binding *b = e->head;
    while (b) {
        if (strcmp(b->name, name) == 0) return b->value;
        b = b->next;
    }
    return NULL;
}

Node *env_subst(Env *e, Node *n) {
    if (!n) return NULL;
    switch (n->type) {
        case N_INT: return node_int(n->i);
        case N_RAT: return node_rat(n->r);
        case N_REAL: return node_real(n->d);
        case N_SYM: {
            Node *v = env_get(e, n->name);
            if (v) return node_clone(v);
            return node_sym(n->name);
        }
        case N_CONST: return node_const(n->name);
        case N_FUNC:
            return node_func(n->func.name, env_subst(e, n->func.arg));
        case N_ADD:
        case N_MUL:
        case N_VECTOR:
        case N_MATRIX: {
            Node **args = malloc(n->list.n * sizeof(Node *));
            for (int i = 0; i < n->list.n; i++)
                args[i] = env_subst(e, n->list.args[i]);
            Node *r = node_alloc_raw();
            r->type = n->type;
            r->list.args = args;
            r->list.n = n->list.n;
            return r;
        }
        case N_POW:
            return node_pow(env_subst(e, n->pow.base),
                            env_subst(e, n->pow.exp));
        case N_EQ:
            return node_eq(env_subst(e, n->eq.lhs),
                           env_subst(e, n->eq.rhs));
        case N_CALL: {
            Node **args = malloc(n->call.n * sizeof(Node *));
            for (int i = 0; i < n->call.n; i++)
                args[i] = env_subst(e, n->call.args[i]);
            return node_call(n->call.fname, args, n->call.n);
        }
        case N_FUNC_DEF:
            return NULL;
    }
    return NULL;
}