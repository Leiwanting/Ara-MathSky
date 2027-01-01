/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* sum.h - 符号求和闭式（v2.2） */
#ifndef SUM_H
#define SUM_H

#include "node.h"

/* 尝试求 sum(expr, var, lo, hi) 的精确闭式。
 * 成功返回新节点（调用者用 node_free 释放）；不支持时返回 NULL，
 * 由调用方回退到逐项迭代。 */
Node *sum_closed_form(Node *expr, const char *var,
                      long long lo, long long hi);

#endif
