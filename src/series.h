/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* series.h - 泰勒级数展开 */
#ifndef SERIES_H
#define SERIES_H

#include "node.h"
#include "number.h"

/* 在 x = point 处展开 expr 到 order 阶（含 order 项） */
Node *series(Node *expr, const char *var, Rational point, int order);

#endif