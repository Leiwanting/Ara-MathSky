/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* order.c - 表达式排序 */
#include <stdlib.h>
#include <string.h>
#include "order.h"

#include "cleanup.h"
static int sort_class(Node *n) {
    if (n->type == N_POW && n->pow.exp->type == N_INT && n->pow.exp->i < 0)
        return 10;
    switch (n->type) {
        case N_SYM:
        case N_POW:
        case N_FUNC:
        case N_MUL:
        case N_ADD:
        case N_CALL:
            return 1;
        case N_CONST:
            return 2;
        case N_INT:
        case N_RAT:
        case N_REAL:
            return 3;
        default:
            return 4;
    }
}

static const char *base_name(Node *n) {
    if (n->type == N_SYM) return n->name;
    if (n->type == N_POW && n->pow.base->type == N_SYM)
        return n->pow.base->name;
    if (n->type == N_FUNC) return n->func.name;
    if (n->type == N_CALL) return n->call.fname;
    return "";
}

static long long base_exp(Node *n) {
    if (n->type == N_SYM) return 1;
    if (n->type == N_POW
        && n->pow.exp->type == N_INT)
        return n->pow.exp->i;
    return 0;
}

int node_compare(Node *a, Node *b) {
    int ca = sort_class(a);
    int cb = sort_class(b);
    if (ca != cb) return ca - cb;

    /* 同类内：先按底数名字 */
    const char *na = base_name(a);
    const char *nb = base_name(b);
    int c = strcmp(na, nb);
    if (c != 0) return c;

    /* 再按指数降序 */
    long long ea = base_exp(a);
    long long eb = base_exp(b);
    if (ea != eb) return (ea > eb) ? -1 : 1;

    /* 最后按结构比较（覆盖 N_ADD/N_MUL/N_CALL 等） */
    return node_compare_struct(a, b);
}