/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* node.h - 表达式树节点定义 */
#ifndef NODE_H
#define NODE_H

#include "number.h"

typedef enum {
    N_INT,
    N_RAT,
    N_REAL,
    N_SYM,
    N_CONST,
    N_FUNC,
    N_ADD,
    N_MUL,
    N_POW,
    N_EQ,
    N_CALL,
    N_FUNC_DEF,
    N_VECTOR,
    N_MATRIX
} NodeType;

typedef struct Node {
    NodeType type;
    union {
        long long i;
        Rational r;      /* mpq_t，节点拥有它 */
        double d;
        char *name;
        struct { struct Node **args; int n; } list;
        struct { struct Node *base, *exp; } pow;
        struct { struct Node *lhs, *rhs; } eq;
        struct { char *fname; struct Node **args; int n; } call;
        struct {
            char *name;
            char **params;
            int nparams;
            struct Node *body;
        } funcdef;
        struct { char *name; struct Node *arg; } func;
    };
    /* 一轮计算的回收登记表（见 cleanup.h） */
    struct Node *reg_prev, *reg_next;
    int reg_active;
} Node;

Node *node_int(long long v);
Node *node_rat(Rational r);              /* 复制 r，节点拥有独立副本 */
Node *node_rat_si(long p, long q);       /* 直接构造 p/q */
Node *node_real(double d);
Node *node_sym(const char *name);
Node *node_const(const char *name);
Node *node_func(const char *name, Node *arg);
Node *node_add(Node *a, Node *b);
Node *node_mul(Node *a, Node *b);
Node *node_pow(Node *base, Node *exp);
Node *node_neg(Node *a);
Node *node_eq(Node *lhs, Node *rhs);
Node *node_call(const char *fname, Node **args, int n);
Node *node_vector(Node **elems, int n);
Node *node_matrix(Node **rows, int n);

Node *node_clone(Node *n);
void node_free(Node *n);

int node_same(Node *a, Node *b);
int node_compare_struct(Node *a, Node *b);

/* 判断节点是否为数值 0 / 1 */
int node_is_zero(Node *n);
int node_is_one(Node *n);

int is_builtin_func(const char *name);
int is_builtin_const(const char *name);

#endif