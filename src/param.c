/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* param.c - 参数方程求导 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "param.h"
#include "diff.h"
#include "simplify.h"
#include "error.h"

#include "cleanup.h"
Node *diff_param(Node *xexpr, Node *yexpr, const char *tvar) {
    if (!xexpr || !yexpr) return NULL;

    /* dx/dt */
    Node *dx = diff(xexpr, tvar);
    if (!dx) error_throw("错误：无法对 x(t) 求导");

    /* dy/dt */
    Node *dy = diff(yexpr, tvar);
    if (!dy) { node_free(dx); error_throw("错误：无法对 y(t) 求导"); }

    /* dy/dx = (dy/dt) * (dx/dt)^(-1) */
    Node *inv_dx = node_pow(dx, node_int(-1));
    Node *result = simplify(node_mul(dy, inv_dx));

    return result;
}