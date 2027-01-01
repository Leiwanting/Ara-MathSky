/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* parser.h - 语法分析接口 */
#ifndef PARSER_H
#define PARSER_H

#include "node.h"
#include "lexer.h"

/* 把 token 列表解析成表达式树 */
/* 出错返回 NULL */
Node *parse(const TokenList *tl);

#endif