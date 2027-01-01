/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* nonlinear.h - 非线性方程组的代入消元求解（v2.2） */
#ifndef NONLINEAR_H
#define NONLINEAR_H

#include "node.h"

/* eqs / vars 同 solve_system。
 * 返回 N_VECTOR：单解时元素是 N_EQ(x, 值)；多解时元素是「解向量」。 */
Node *solve_system_nonlinear(Node *eqs, Node *vars);

#endif
