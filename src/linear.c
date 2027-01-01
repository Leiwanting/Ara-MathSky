/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* linear.c - 线性方程组与矩阵运算 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "linear.h"
#include "rref.h"
#include "simplify.h"
#include "error.h"

#include "cleanup.h"
static int square_size(Node *m) {
    if (!m || m->type != N_MATRIX) return 0;
    int n = m->list.n;
    if (n == 0) return 0;
    for (int i = 0; i < n; i++) {
        if (m->list.args[i]->type != N_VECTOR) return 0;
        if (m->list.args[i]->list.n != n) return 0;
    }
    return n;
}

static Node *identity_matrix(int n) {
    Node **rows = cleanup_alloc(n * sizeof(Node *));
    for (int i = 0; i < n; i++) {
        Node **elems = cleanup_alloc(n * sizeof(Node *));
        for (int j = 0; j < n; j++)
            elems[j] = node_int(i == j ? 1 : 0);
        rows[i] = node_vector(elems, n);
    }
    return node_matrix(rows, n);
}

static Node *augment_matrix(Node *A, Node *B) {
    int m = A->list.n;
    int n = A->list.args[0]->list.n;
    int k = B->list.args[0]->list.n;
    Node **newrows = cleanup_alloc(m * sizeof(Node *));
    for (int i = 0; i < m; i++) {
        Node **elems = cleanup_alloc((n + k) * sizeof(Node *));
        for (int j = 0; j < n; j++)
            elems[j] = node_clone(A->list.args[i]->list.args[j]);
        for (int j = 0; j < k; j++)
            elems[n + j] = node_clone(B->list.args[i]->list.args[j]);
        newrows[i] = node_vector(elems, n + k);
    }
    return node_matrix(newrows, m);
}

static Node *augment_vector(Node *A, Node *b) {
    int m = A->list.n;
    int n = A->list.args[0]->list.n;
    Node **newrows = cleanup_alloc(m * sizeof(Node *));
    for (int i = 0; i < m; i++) {
        Node **elems = cleanup_alloc((n + 1) * sizeof(Node *));
        for (int j = 0; j < n; j++)
            elems[j] = node_clone(A->list.args[i]->list.args[j]);
        elems[n] = node_clone(b->list.args[i]);
        newrows[i] = node_vector(elems, n + 1);
    }
    return node_matrix(newrows, m);
}

static Node *augment_identity(Node *A) {
    int n = A->list.n;
    Node **newrows = cleanup_alloc(n * sizeof(Node *));
    for (int i = 0; i < n; i++) {
        Node **elems = cleanup_alloc(2 * n * sizeof(Node *));
        for (int j = 0; j < n; j++)
            elems[j] = node_clone(A->list.args[i]->list.args[j]);
        for (int j = 0; j < n; j++)
            elems[n + j] = node_int(i == j ? 1 : 0);
        newrows[i] = node_vector(elems, 2 * n);
    }
    return node_matrix(newrows, n);
}

/*
 * 检查 R（RREF 后的增广矩阵）：
 *   左边 n 列，右边 k 列（k=1 时是向量情形）
 *   - 无解：某行左边全零、右边某列非零
 *   - 无穷多解：左边有非主元列
 *   否则返回 pivot_row（长度 n，pivot_row[j] 是变量 j 的主元所在行）
 */
static int *check_and_pivot(Node *R, int m, int n, int k) {
    int total_cols = n + k;

    /* 1) 无解检测 */
    for (int i = 0; i < m; i++) {
        int left_zero = 1;
        for (int j = 0; j < n; j++) {
            if (!node_is_zero(R->list.args[i]->list.args[j])) {
                left_zero = 0;
                break;
            }
        }
        if (left_zero) {
            for (int j = n; j < total_cols; j++) {
                if (!node_is_zero(R->list.args[i]->list.args[j])) {
                    error_throw("错误：方程组无解");
                }
            }
        }
    }

    /* 2) 找主元 */
    int *pivot_row = cleanup_alloc(n * sizeof(int));
    for (int j = 0; j < n; j++) pivot_row[j] = -1;

    for (int i = 0; i < m; i++) {
        int pc = -1;
        for (int j = 0; j < n; j++) {
            if (!node_is_zero(R->list.args[i]->list.args[j])) {
                pc = j;
                break;
            }
        }
        if (pc == -1) continue;
        pivot_row[pc] = i;
    }

    /* 3) 自由变量 → 无穷多解 */
    for (int j = 0; j < n; j++) {
        if (pivot_row[j] == -1) {
            cleanup_free(pivot_row);
            error_throw("错误：方程组有无穷多解（存在自由变量）");
        }
    }
    return pivot_row;
}

Node *solve_linear(Node *A, Node *b) {
    if (!A || A->type != N_MATRIX)
        error_throw("错误：solve_linear 的第一个参数必须是矩阵");
    if (!b || (b->type != N_VECTOR && b->type != N_MATRIX))
        error_throw("错误：solve_linear 的第二个参数必须是向量或矩阵");

    int m = A->list.n;
    int n = A->list.args[0]->list.n;

    if (b->list.n != m)
        error_throw("错误：A 的行数（%d）与 b 的行数（%d）不匹配",
                    m, b->list.n);

    /* 向量情形 */
    if (b->type == N_VECTOR) {
        Node *aug = augment_vector(A, b);
        Node *R = rref(aug);
        node_free(aug);

        int *pivot_row = check_and_pivot(R, m, n, 1);

        Node **sol = cleanup_alloc(n * sizeof(Node *));
        for (int i = 0; i < n; i++) {
            Node *v = R->list.args[pivot_row[i]]->list.args[n];
            sol[i] = simplify(node_clone(v));
        }
        cleanup_free(pivot_row);
        node_free(R);
        return node_vector(sol, n);
    }

    /* 矩阵情形 */
    if (m == 0)
        error_throw("错误：B 不能为空");
    if (b->list.args[0]->type != N_VECTOR)
        error_throw("错误：B 的每一行必须是向量");

    int k = b->list.args[0]->list.n;
    for (int i = 0; i < m; i++) {
        if (b->list.args[i]->type != N_VECTOR)
            error_throw("错误：B 的每一行必须是向量");
        if (b->list.args[i]->list.n != k)
            error_throw("错误：B 的各行列数不一致");
    }

    Node *aug = augment_matrix(A, b);
    Node *R = rref(aug);
    node_free(aug);

    int *pivot_row = check_and_pivot(R, m, n, k);

    Node **sol_rows = cleanup_alloc(n * sizeof(Node *));
    for (int i = 0; i < n; i++) {
        Node **elems = cleanup_alloc(k * sizeof(Node *));
        for (int j = 0; j < k; j++) {
            Node *v = R->list.args[pivot_row[i]]->list.args[n + j];
            elems[j] = simplify(node_clone(v));
        }
        sol_rows[i] = node_vector(elems, k);
    }
    cleanup_free(pivot_row);
    node_free(R);
    return node_matrix(sol_rows, n);
}

Node *inverse(Node *A) {
    int n = square_size(A);
    if (n == 0)
        error_throw("错误：inverse 需要一个方阵");

    Node *aug = augment_identity(A);
    Node *R = rref(aug);
    node_free(aug);

    for (int i = 0; i < n; i++) {
        for (int j = 0; j < n; j++) {
            Node *v = R->list.args[i]->list.args[j];
            if (i == j) {
                if (!node_is_one(v)) {
                    node_free(R);
                    error_throw("错误：矩阵不可逆");
                }
            } else {
                if (!node_is_zero(v)) {
                    node_free(R);
                    error_throw("错误：矩阵不可逆");
                }
            }
        }
    }

    Node **newrows = cleanup_alloc(n * sizeof(Node *));
    for (int i = 0; i < n; i++) {
        Node **elems = cleanup_alloc(n * sizeof(Node *));
        for (int j = 0; j < n; j++) {
            elems[j] = simplify(node_clone(R->list.args[i]->list.args[n + j]));
        }
        newrows[i] = node_vector(elems, n);
    }
    node_free(R);
    return node_matrix(newrows, n);
}

Node *trace(Node *A) {
    int n = square_size(A);
    if (n == 0)
        error_throw("错误：trace 需要一个方阵");

    Node *sum = node_int(0);
    for (int i = 0; i < n; i++) {
        Node *d = A->list.args[i]->list.args[i];
        sum = simplify(node_add(sum, node_clone(d)));
    }
    return sum;
}

Node *rank(Node *A) {
    if (!A || A->type != N_MATRIX)
        error_throw("错误：rank 需要一个矩阵");

    Node *R = rref(A);
    int rows = R->list.n;
    int cols = R->list.args[0]->list.n;

    int r = 0;
    for (int i = 0; i < rows; i++) {
        int nonzero = 0;
        for (int j = 0; j < cols; j++) {
            if (!node_is_zero(R->list.args[i]->list.args[j])) {
                nonzero = 1;
                break;
            }
        }
        if (nonzero) r++;
    }
    node_free(R);
    return node_int(r);
}

Node *nullspace(Node *A) {
    if (!A || A->type != N_MATRIX)
        error_throw("错误：nullspace 需要一个矩阵");

    int m = A->list.n;
    int n = A->list.args[0]->list.n;

    Node *R = rref(A);

    int *pivot_col = cleanup_alloc((m < n ? m : n) * sizeof(int));
    int *is_pivot = cleanup_calloc(n, sizeof(int));
    int rank_n = 0;
    for (int i = 0; i < m; i++) {
        int pc = -1;
        for (int j = 0; j < n; j++) {
            if (!node_is_zero(R->list.args[i]->list.args[j])) {
                pc = j;
                break;
            }
        }
        if (pc == -1) continue;
        if (rank_n < (m < n ? m : n))
            pivot_col[rank_n] = pc;
        is_pivot[pc] = 1;
        rank_n++;
    }

    int *free_cols = cleanup_alloc(n * sizeof(int));
    int nfree = 0;
    for (int j = 0; j < n; j++)
        if (!is_pivot[j]) free_cols[nfree++] = j;

    Node **rows;
    int nrows;

    if (nfree == 0) {
        nrows = 1;
        rows = cleanup_alloc(sizeof(Node *));
        Node **elems = cleanup_alloc(n * sizeof(Node *));
        for (int j = 0; j < n; j++) elems[j] = node_int(0);
        rows[0] = node_vector(elems, n);
    } else {
        nrows = nfree;
        rows = cleanup_alloc(nfree * sizeof(Node *));
        for (int k = 0; k < nfree; k++) {
            int fc = free_cols[k];
            Node **elems = cleanup_alloc(n * sizeof(Node *));
            for (int j = 0; j < n; j++) elems[j] = node_int(0);
            node_free(elems[fc]);
            elems[fc] = node_int(1);
            for (int i = 0; i < rank_n; i++) {
                int pc = pivot_col[i];
                Node *neg = node_neg(node_clone(R->list.args[i]->list.args[fc]));
                node_free(elems[pc]);
                elems[pc] = simplify(neg);
            }
            rows[k] = node_vector(elems, n);
        }
    }

    cleanup_free(pivot_col);
    cleanup_free(is_pivot);
    cleanup_free(free_cols);
    node_free(R);
    return node_matrix(rows, nrows);
}

Node *mat_pow(Node *A, long long n) {
    int sz = square_size(A);
    if (sz == 0)
        error_throw("错误：mat_pow 需要一个方阵");

    if (n < 0) {
        Node *inv = inverse(A);
        Node *r = mat_pow(inv, -n);
        node_free(inv);
        return r;
    }

    Node *result = identity_matrix(sz);
    if (n == 0) return result;

    Node *base = node_clone(A);
    while (n > 0) {
        if (n & 1) {
            result = simplify(node_mul(result, node_clone(base)));
        }
        n >>= 1;
        if (n > 0) {
            Node *sq = simplify(node_mul(node_clone(base), node_clone(base)));
            node_free(base);
            base = sq;
        }
    }
    node_free(base);
    return result;
}

Node *diag(Node *v) {
    if (!v || v->type != N_VECTOR)
        error_throw("错误：diag 需要一个向量");

    int n = v->list.n;
    Node **rows = cleanup_alloc(n * sizeof(Node *));
    for (int i = 0; i < n; i++) {
        Node **elems = cleanup_alloc(n * sizeof(Node *));
        for (int j = 0; j < n; j++) {
            if (i == j)
                elems[j] = node_clone(v->list.args[i]);
            else
                elems[j] = node_int(0);
        }
        rows[i] = node_vector(elems, n);
    }
    return node_matrix(rows, n);
}