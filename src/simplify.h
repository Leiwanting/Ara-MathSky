/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* simplify.h - 化简器接口 */
#ifndef SIMPLIFY_H
#define SIMPLIFY_H

#include "node.h"

/* 化简表达式树，释放旧树，返回新树 */
Node *simplify(Node *n);

/* 重置化简步数计数器（每次顶层求值前调用） */
void simplify_reset_steps(void);

#endif