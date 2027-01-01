/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* function.h - 函数对象 */
#ifndef FUNCTION_H
#define FUNCTION_H

#include "node.h"

typedef struct Function {
    char *name;
    char **params;    /* 参数名列表 */
    int nparams;
    Node *body;       /* 函数体，函数对象拥有它 */
    struct Function *next;
} Function;

/* 函数表 */
typedef struct {
    Function *head;
} FuncTable;

FuncTable *functable_new(void);
void functable_free(FuncTable *ft);

void functable_set(FuncTable *ft, const char *name,
                   char **params, int nparams, Node *body);

Function *functable_get(FuncTable *ft, const char *name);

#endif