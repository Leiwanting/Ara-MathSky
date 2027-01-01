/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* implicit.h - 隐函数求导 */
#ifndef IMPLICIT_H
#define IMPLICIT_H

#include "node.h"

/* F(x, y) = 0，求 dy/dx：dy/dx = -(∂F/∂x) / (∂F/∂y) */
Node *diff_implicit(Node *F, const char *yvar, const char *xvar);

#endif