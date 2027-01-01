/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* linear.h - 线性方程组与矩阵运算 */
#ifndef LINEAR_H
#define LINEAR_H

#include "node.h"

/* 解 A·x = b，返回解向量；无解或无穷多解时报错 */
Node *solve_linear(Node *A, Node *b);

/* 方阵求逆；不可逆时报错 */
Node *inverse(Node *A);

/* 方阵的迹（对角线元素之和） */
Node *trace(Node *A);

/* 矩阵的秩（行最简形非零行数） */
Node *rank(Node *A);

/* 零空间的一组基；返回矩阵，每行是一个基向量。
   若零空间只有零向量，返回一行全零。 */
Node *nullspace(Node *A);

/* 方阵的整数幂；n < 0 时先求逆 */
Node *mat_pow(Node *A, long long n);

/* 向量 → 对角矩阵 */
Node *diag(Node *v);

#endif