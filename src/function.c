/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* function.c - 函数对象实现 */
#include <stdlib.h>
#include <string.h>
#include "function.h"

FuncTable *functable_new(void) {
    FuncTable *ft = malloc(sizeof(FuncTable));
    ft->head = NULL;
    return ft;
}

void functable_free(FuncTable *ft) {
    if (!ft) return;
    Function *f = ft->head;
    while (f) {
        Function *next = f->next;
        free(f->name);
        for (int i = 0; i < f->nparams; i++) free(f->params[i]);
        free(f->params);
        node_free(f->body);
        free(f);
        f = next;
    }
    free(ft);
}

void functable_set(FuncTable *ft, const char *name,
                   char **params, int nparams, Node *body) {
    /* 如果已有，覆盖 */
    Function *f = ft->head;
    while (f) {
        if (strcmp(f->name, name) == 0) {
            for (int i = 0; i < f->nparams; i++) free(f->params[i]);
            free(f->params);
            node_free(f->body);
            f->params = params;
            f->nparams = nparams;
            f->body = body;
            return;
        }
        f = f->next;
    }
    Function *nf = malloc(sizeof(Function));
    nf->name = strdup(name);
    nf->params = params;
    nf->nparams = nparams;
    nf->body = body;
    nf->next = ft->head;
    ft->head = nf;
}

Function *functable_get(FuncTable *ft, const char *name) {
    Function *f = ft->head;
    while (f) {
        if (strcmp(f->name, name) == 0) return f;
        f = f->next;
    }
    return NULL;
}