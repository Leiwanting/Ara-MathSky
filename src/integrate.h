/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* integrate.h - 积分 */
#ifndef INTEGRATE_H
#define INTEGRATE_H

#include "node.h"

/* 对 expr 关于 var 积分，返回新的表达式树（已化简） */
Node *integrate(Node *expr, const char *var);

#endif