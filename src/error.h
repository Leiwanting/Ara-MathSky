/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* error.h - 错误处理 */
#ifndef ERROR_H
#define ERROR_H

#include <setjmp.h>

extern jmp_buf g_error_jmp;
extern int g_error_active;
/* 试探性求解时临时置 1：仍 longjmp，但不向 stderr 打印 */
extern int g_error_silent;

/* 抛出错误：打印信息，如果 active 则 longjmp，否则 exit */
void error_throw(const char *fmt, ...);

#endif