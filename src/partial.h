/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* partial.h - 部分分式分解 */
#ifndef PARTIAL_H
#define PARTIAL_H

#include "node.h"

/* 一项 A/(x - r)^power */
typedef struct {
    Node *root;    /* r */
    Node *coeff;   /* A */
    int   power;   /* >= 1 */
} PFTerm;

/* v2.4：把 P/Q 分解成 Σ A_{i,k}/(x-r_i)^k，支持重因子。
 *
 * 成功返回 1：*terms 指向 cleanup_alloc 的数组，长度写入 *n；
 * 调用方负责 node_free 每个 root / coeff 及 cleanup_free 数组。
 * 失败返回 0（不抛错）：Q 不是首一线性因子的幂之积，或重数过大。
 *
 * 与旧版留数法不同，重根用高阶导数：
 *   G_i(x) = (x-r_i)^{m_i} · P(x)/Q(x) = P(x) / ∏_{j≠i}(x-r_j)^{m_j}
 *   A_{i,k} = G_i^{(m_i-k)}(r_i) / (m_i-k)!
 */
int partial_fraction_decompose(Node *P, Node *Q, const char *var,
                               PFTerm **terms, int *n);

/* 组装成表达式供 REPL 的 partial_fraction 命令使用；失败时 error_throw */
Node *partial_fraction(Node *P, Node *Q, const char *var);

#endif
