/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* factor.h - 因式分解 */
#ifndef FACTOR_H
#define FACTOR_H

#include "node.h"

/* 因式分解：识别差平方、完全平方等常见模式 */
Node *factor(Node *n);

#endif