/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* implicit.c - 隐函数求导 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "implicit.h"
#include "diff.h"
#include "simplify.h"
#include "error.h"

#include "cleanup.h"
Node *diff_implicit(Node *F, const char *yvar, const char *xvar) {
    if (!F) return NULL;

    /* ∂F/∂x */
    Node *dF_dx = diff(F, xvar);

    /* ∂F/∂y */
    Node *dF_dy = diff(F, yvar);

    /* dy/dx = -(∂F/∂x) / (∂F/∂y) */
    Node *neg_dx = node_neg(dF_dx);
    Node *inv_dy = node_pow(dF_dy, node_int(-1));
    Node *result = simplify(node_mul(neg_dx, inv_dy));

    return result;
}