/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* number.c - 有理数实现（GMP 后端） */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include "number.h"
#include "error.h"

#include "cleanup.h"
void rat_init(Rational r) {
    cleanup_rat_init(r);
}

void rat_clear(Rational r) {
    cleanup_rat_clear(r);
}

void rat_set(Rational r, Rational a) {
    mpq_set(r, a);
}

void rat_set_si(Rational r, long p, long q) {
    if (q == 0) error_throw("错误：除以 0");
    /* GMP 的 mpq_set_si 分母是 unsigned long：直接传负数会被当成
       2^64-1。把符号整体挪到分子，并对 LLONG_MIN 做无溢出的取绝对值。 */
    unsigned long uq = q < 0
        ? (unsigned long)(-(q + 1)) + 1UL
        : (unsigned long)q;
    mpq_set_si(r, p, uq);
    if (q < 0) mpq_neg(r, r);
    mpq_canonicalize(r);
}

void rat_from_int(Rational r, long v) {
    mpq_set_si(r, v, 1);
}

void rat_from_str(Rational r, const char *s) {
    if (mpq_set_str(r, s, 10) != 0)
        error_throw("错误：无法解析整数 '%s'", s);
    mpq_canonicalize(r);
}

void rat_add(Rational r, Rational a, Rational b) {
    mpq_add(r, a, b);
}

void rat_sub(Rational r, Rational a, Rational b) {
    mpq_sub(r, a, b);
}

void rat_mul(Rational r, Rational a, Rational b) {
    mpq_mul(r, a, b);
}

void rat_div(Rational r, Rational a, Rational b) {
    if (mpq_sgn(b) == 0) error_throw("错误：除以 0");
    mpq_div(r, a, b);
}

void rat_pow(Rational r, Rational a, long e) {
    if (e == 0) {
        mpq_set_si(r, 1, 1);
        return;
    }
    /* LLONG_MIN 取负是 UB；同时挡住会吃掉 GB 级内存的超大指数 */
    if (e == LLONG_MIN || e > 1000000L || e < -1000000L)
        error_throw("错误：指数过大");
    if (e < 0) {
        if (mpq_sgn(a) == 0) error_throw("错误：除以 0");
        mpq_inv(r, a);
        mpz_pow_ui(mpq_numref(r), mpq_numref(r), (unsigned long)(-e));
        mpz_pow_ui(mpq_denref(r), mpq_denref(r), (unsigned long)(-e));
        mpq_canonicalize(r);
        return;
    }
    mpz_pow_ui(mpq_numref(r), mpq_numref(a), (unsigned long)e);
    mpz_pow_ui(mpq_denref(r), mpq_denref(a), (unsigned long)e);
    mpq_canonicalize(r);
}

bool rat_eq(Rational a, Rational b) {
    return mpq_cmp(a, b) == 0;
}

bool rat_is_zero(Rational a) {
    return mpq_sgn(a) == 0;
}

bool rat_is_one(Rational a) {
    return mpq_cmp_ui(a, 1, 1) == 0;
}

bool rat_is_int(Rational a) {
    return mpz_cmp_ui(mpq_denref(a), 1) == 0;
}

bool rat_is_inf(Rational a) {
    (void)a;
    return false;
}

char *rat_to_str(Rational a) {
    char *s = mpq_get_str(NULL, 10, a);
    if (!s) error_throw("错误：内存不足");
    return s;
}

double rat_to_double(Rational a) {
    return mpq_get_d(a);
}

long rat_num(Rational a) {
    if (!mpz_fits_slong_p(mpq_numref(a))) error_throw("错误：分子超出 long 范围");
    return mpz_get_si(mpq_numref(a));
}

long rat_den(Rational a) {
    if (!mpz_fits_slong_p(mpq_denref(a))) error_throw("错误：分母超出 long 范围");
    return mpz_get_si(mpq_denref(a));
}