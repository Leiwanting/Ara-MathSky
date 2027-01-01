/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* det.h - 行列式 */
#ifndef DET_H
#define DET_H

#include "node.h"

/* 计算方阵的行列式，返回表达式（通常是精确分数） */
Node *det(Node *matrix);

#endif