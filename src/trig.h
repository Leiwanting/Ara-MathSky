/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* trig.h - 三角恒等式显式变换（v2.3） */
#ifndef TRIG_H
#define TRIG_H

#include "node.h"

/* trigexpand：和角 / 倍角展开
 *   sin(2u)      → 2 sin(u) cos(u)
 *   cos(2u)      → cos(u)^2 - sin(u)^2
 *   sin(a+b)     → sin(a)cos(b) + cos(a)sin(b)
 *   cos(a+b)     → cos(a)cos(b) - sin(a)sin(b)
 * 不做最终 simplify：否则化简器的 2sin(u)cos(u)→sin(2u) 规则会把结果吃回去。
 */
Node *trig_expand(Node *expr);

/* trigreduce：降幂 + 和差化积
 *   sin(u)^2     → (1 - cos(2u))/2
 *   cos(u)^2     → (1 + cos(2u))/2
 *   sin(a)±sin(b) → 2 sin/cos((a+b)/2) · sin/cos((a-b)/2)
 *   cos(a)±cos(b) → 同上（含负号）
 * 半角 sin(u/2)^2 由降幂规则自动得到 (1-cos(u))/2。
 */
Node *trig_reduce(Node *expr);

#endif
