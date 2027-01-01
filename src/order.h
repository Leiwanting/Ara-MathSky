/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* order.h - 表达式排序 */
#ifndef ORDER_H
#define ORDER_H

#include "node.h"

/* 比较两个节点，返回 <0、0、>0 */
int node_compare(Node *a, Node *b);

#endif