/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* number.h - 有理数类型与运算（GMP 后端） */
#ifndef NUMBER_H
#define NUMBER_H

#include <stdbool.h>
#include <gmp.h>

typedef mpq_t Rational;

void rat_init(Rational r);
void rat_clear(Rational r);

void rat_set(Rational r, Rational a);
void rat_set_si(Rational r, long p, long q);
void rat_from_int(Rational r, long v);
void rat_from_str(Rational r, const char *s);   /* 从十进制字符串解析 */

void rat_add(Rational r, Rational a, Rational b);
void rat_sub(Rational r, Rational a, Rational b);
void rat_mul(Rational r, Rational a, Rational b);
void rat_div(Rational r, Rational a, Rational b);
void rat_pow(Rational r, Rational a, long e);

bool rat_eq(Rational a, Rational b);
bool rat_is_zero(Rational a);
bool rat_is_one(Rational a);
bool rat_is_int(Rational a);
bool rat_is_inf(Rational a);

char *rat_to_str(Rational a);
double rat_to_double(Rational a);

long rat_num(Rational a);
long rat_den(Rational a);

#endif