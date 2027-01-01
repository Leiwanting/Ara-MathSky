/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* rules.h - 函数化简规则 */
#ifndef RULES_H
#define RULES_H

#include "node.h"

/* 化简内置函数调用，arg 是已化简的参数 */
/* 返回新节点，或 NULL 表示无适用规则 */
/* 返回的节点不持有 arg，arg 由调用者释放 */
Node *rules_simplify_func(const char *fname, Node *arg);

/* 匹配 sin(u)^2 或 cos(u)^2，返回 u（借用）或 NULL */
/* *kind: 1=sin, 2=cos */
Node *rules_match_sincos_sq(Node *n, int *kind);

/* 匹配 Mul 里 sin(u) 和 cos(u) 各一个 */
int rules_match_sincos_pair(Node **factors, int nf, Node **u_out);

/* 判断节点是否是 log(x) 或 ln(x)，是则 *arg_out = x */
int rules_is_log(Node *n, Node **arg_out);

#endif