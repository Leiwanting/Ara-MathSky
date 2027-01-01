/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* print.h - 打印器：树 → 数学记号 / LaTeX */
#ifndef PRINT_H
#define PRINT_H

#include "node.h"

typedef enum {
    PRINT_NORMAL,
    PRINT_LATEX
} PrintMode;

extern PrintMode g_print_mode;

void print_set_mode(PrintMode m);
PrintMode print_get_mode(void);

/* 把表达式树按当前模式打印，输出到 stdout */
void print_expr(Node *n);

/* 把表达式树按当前模式打印成字符串，返回动态分配的字符串 */
char *expr_to_str(Node *n);

#endif