/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* det.c - 行列式（n≤4 拉普拉斯展开，n>4 高斯消元 O(n³)） */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "det.h"
#include "simplify.h"
#include "expand.h"
#include "error.h"

#include "cleanup.h"
/* 检查是否方阵，返回阶数；不合法返回 0 */
static int matrix_size(Node *m) {
    if (!m || m->type != N_MATRIX) return 0;
    int n = m->list.n;
    if (n == 0) return 0;
    for (int i = 0; i < n; i++) {
        Node *row = m->list.args[i];
        if (row->type != N_VECTOR) return 0;
        if (row->list.n != n) return 0;
    }
    return n;
}

static Node *clone_matrix(Node *m) {
    int n = m->list.n;
    Node **rows = cleanup_alloc(n * sizeof(Node *));
    for (int i = 0; i < n; i++)
        rows[i] = node_clone(m->list.args[i]);
    return node_matrix(rows, n);
}

/*
 * 拉普拉斯展开：按第一行展开
 *   只 simplify，不 expand——中间结果保留成乘积，最后顶层 expand 一次
 */
static Node *det_laplace(Node *m) {
    int n = m->list.n;

    if (n == 1) {
        return node_clone(m->list.args[0]->list.args[0]);
    }
    if (n == 2) {
        Node *a = node_clone(m->list.args[0]->list.args[0]);
        Node *b = node_clone(m->list.args[0]->list.args[1]);
        Node *c = node_clone(m->list.args[1]->list.args[0]);
        Node *d = node_clone(m->list.args[1]->list.args[1]);
        Node *ad = node_mul(a, d);
        Node *bc = node_mul(b, c);
        return simplify(node_add(ad, node_neg(bc)));
    }

    Node *sum = node_int(0);
    for (int j = 0; j < n; j++) {
        Node *coef = m->list.args[0]->list.args[j];
        if (node_is_zero(coef)) continue;

        /* 余子式：去掉第 0 行第 j 列 */
        Node **minor_rows = cleanup_alloc((n - 1) * sizeof(Node *));
        for (int i = 1; i < n; i++) {
            Node **elems = cleanup_alloc((n - 1) * sizeof(Node *));
            int col = 0;
            for (int jj = 0; jj < n; jj++) {
                if (jj == j) continue;
                elems[col++] = node_clone(m->list.args[i]->list.args[jj]);
            }
            minor_rows[i - 1] = node_vector(elems, n - 1);
        }
        Node *minor = node_matrix(minor_rows, n - 1);
        Node *minor_det = det_laplace(minor);
        node_free(minor);

        Node *term = node_mul(node_clone(coef), minor_det);
        if (j % 2 == 1)
            term = node_neg(term);

        sum = node_add(sum, term);
    }
    return simplify(sum);
}

/* 高斯消元路径（n > 4 时用） */
static Node *det_gauss(Node *m) {
    int n = matrix_size(m);
    Node *r = clone_matrix(m);
    Node *result = node_int(1);
    int sign = 1;

    for (int k = 0; k < n; k++) {
        int pivot = -1;
        for (int i = k; i < n; i++) {
            if (!node_is_zero(r->list.args[i]->list.args[k])) {
                pivot = i;
                break;
            }
        }
        if (pivot == -1) {
            node_free(r);
            node_free(result);
            return node_int(0);
        }

        if (pivot != k) {
            Node *tmp = r->list.args[k];
            r->list.args[k] = r->list.args[pivot];
            r->list.args[pivot] = tmp;
            sign = -sign;
        }

        Node *p = r->list.args[k]->list.args[k];
        result = simplify(node_mul(result, node_clone(p)));

        for (int i = k + 1; i < n; i++) {
            Node *f = r->list.args[i]->list.args[k];
            if (node_is_zero(f)) continue;
            Node *inv_p = simplify(node_pow(node_clone(p), node_int(-1)));
            Node *factor = simplify(node_mul(node_clone(f), inv_p));
            for (int j = k; j < n; j++) {
                Node *old = r->list.args[i]->list.args[j];
                Node *mul = node_mul(node_clone(factor),
                                     node_clone(r->list.args[k]->list.args[j]));
                Node *new_val = simplify(
                    node_add(node_clone(old), node_neg(mul)));
                r->list.args[i]->list.args[j] = new_val;
                node_free(old);
            }
            node_free(factor);
        }
    }

    node_free(r);
    if (sign == -1)
        result = node_neg(result);
    return result;
}

Node *det(Node *m) {
    int n = matrix_size(m);
    if (n == 0)
        error_throw("错误：det 需要一个方阵");

    Node *r;
    if (n <= 4) {
        /* 小矩阵：拉普拉斯，纯乘加，不产生分数 */
        r = det_laplace(m);
    } else {
        /* 大矩阵：高斯消元 O(n³) */
        r = det_gauss(m);
    }

    r = expand(r);
    return simplify(r);
}