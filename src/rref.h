/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* rref.h - 行最简形（RREF） */
#ifndef RREF_H
#define RREF_H

#include "node.h"

/* 计算矩阵的行最简形，精确有理数路径 */
Node *rref(Node *matrix);

#endif