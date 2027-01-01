/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* rref.c - 行最简形 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rref.h"
#include "simplify.h"
#include "error.h"

#include "cleanup.h"
static int matrix_dims(Node *m, int *rows, int *cols) {
    if (!m || m->type != N_MATRIX) return 0;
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

static Node *clone_matrix(Node *m) {
    int n = m->list.n;
    Node **rows = cleanup_alloc(n * sizeof(Node *));
    for (int i = 0; i < n; i++)
        rows[i] = node_clone(m->list.args[i]);
    return node_matrix(rows, n);
}

Node *rref(Node *m) {
    int rows = 0, cols = 0;
    if (!matrix_dims(m, &rows, &cols))
        error_throw("错误：rref 需要一个矩阵");

    Node *r = clone_matrix(m);

    int pr = 0;
    for (int pc = 0; pc < cols && pr < rows; pc++) {
        /* 找主元 */
        int pivot = -1;
        for (int i = pr; i < rows; i++) {
            if (!node_is_zero(r->list.args[i]->list.args[pc])) {
                pivot = i;
                break;
            }
        }
        if (pivot == -1) continue;

        /* 交换行 */
        if (pivot != pr) {
            Node *tmp = r->list.args[pr];
            r->list.args[pr] = r->list.args[pivot];
            r->list.args[pivot] = tmp;
        }

        /* 主元归一：整行乘以 inv_p */
        if (!node_is_one(r->list.args[pr]->list.args[pc])) {
            Node *p_clone = node_clone(r->list.args[pr]->list.args[pc]);
            Node *inv_p = simplify(node_pow(p_clone, node_int(-1)));
            for (int j = 0; j < cols; j++) {
                Node *old = r->list.args[pr]->list.args[j];
                Node *new_val = simplify(node_mul(node_clone(old),
                                                  node_clone(inv_p)));
                r->list.args[pr]->list.args[j] = new_val;
                node_free(old);
            }
            node_free(inv_p);
        }

        /* 消去这一列其他行 */
        for (int i = 0; i < rows; i++) {
            if (i == pr) continue;
            Node *f = r->list.args[i]->list.args[pc];
            if (node_is_zero(f)) continue;

            /* 先克隆 f：j 循环里 j == pc 时会把 f 释放掉 */
            Node *f_clone = node_clone(f);

            for (int j = 0; j < cols; j++) {
                Node *old = r->list.args[i]->list.args[j];
                Node *mul = node_mul(node_clone(f_clone),
                                     node_clone(r->list.args[pr]->list.args[j]));
                Node *new_val = simplify(
                    node_add(node_clone(old), node_neg(mul)));
                r->list.args[i]->list.args[j] = new_val;
                node_free(old);
            }

            node_free(f_clone);
        }

        pr++;
    }

    return r;
}