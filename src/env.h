/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* env.h - 变量环境 */
#ifndef ENV_H
#define ENV_H

#include "node.h"

typedef struct Binding {
    char *name;
    Node *value;        /* 指向表达式树，env 拥有它 */
    struct Binding *next;
} Binding;

typedef struct {
    Binding *head;
} Env;

Env *env_new(void);
void env_free(Env *e);

/* 设置绑定，覆盖已有的 */
void env_set(Env *e, const char *name, Node *value);

/* 查找绑定，没找到返回 NULL */
Node *env_get(Env *e, const char *name);

/* 把表达式里的所有符号，凡是在 env 里有的，都替换成绑定的值 */
/* 返回新树，不修改原树 */
Node *env_subst(Env *e, Node *n);

#endif