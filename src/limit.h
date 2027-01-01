/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* limit.h - 符号极限（v2.3） */
#ifndef LIMIT_H
#define LIMIT_H

#include "node.h"

/* 求 expr 在 var → target 时的极限。
 *
 * kind: 0 = 有限点（target 为该点的表达式节点），1 = +inf，-1 = -inf
 * 返回新节点（精确表达式，调用者负责 node_free）；
 * 返回 NULL 表示符号方法无法判定，调用方应回退到数值逼近。
 */
Node *limit_symbolic(Node *expr, const char *var, int kind, Node *target);

#endif
