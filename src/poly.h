/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* poly.h - 多项式运算 */
#ifndef POLY_H
#define POLY_H

#include "node.h"

/* 单变量多项式，coeffs[i] 是 x^i 的系数 */
typedef struct {
    Node **coeffs;
    int degree;      /* 最高次（coeffs 数量 = degree+1） */
} Poly;

Poly *poly_new(int degree);
void poly_free(Poly *p);

/* 从表达式提取关于 var 的多项式 */
Poly *poly_from_expr(Node *n, const char *var);

/* 转回表达式 */
Node *poly_to_expr(Poly *p, const char *var);

/* 多项式除法：返回商，*rem 存放余数 */
Poly *poly_div(Poly *a, Poly *b, Poly **rem);

/* 最大公因式 */
Poly *poly_gcd(Poly *a, Poly *b);

#endif