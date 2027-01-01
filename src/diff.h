/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* diff.h - 求导 */
#ifndef DIFF_H
#define DIFF_H

#include "node.h"

/* 对 expr 关于 var 求导，返回新的表达式树（已化简） */
Node *diff(Node *expr, const char *var);

#endif