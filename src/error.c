/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* error.c - 错误处理 */
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include "error.h"
#include "cleanup.h"

#include "cleanup.h"
jmp_buf g_error_jmp;
int g_error_active = 0;
int g_error_silent = 0;

void error_throw(const char *fmt, ...) {
    if (!g_error_silent) {
        va_list ap;
        va_start(ap, fmt);
        vfprintf(stderr, fmt, ap);
        va_end(ap);
        fprintf(stderr, "\n");
    }

    if (g_error_active) {
        cleanup_numeric_now();
        longjmp(g_error_jmp, 1);
    }
    cleanup_numeric_now();
    exit(1);
}