/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* lexer.h - 词法分析接口 */
#ifndef LEXER_H
#define LEXER_H

typedef enum {
    TOK_INT,      /* 整数 */
    TOK_REAL,     /* 十进制小数（解析成精确有理数） */
    TOK_IDENT,    /* 标识符 */
    TOK_PLUS,     /* + */
    TOK_MINUS,    /* - */
    TOK_STAR,     /* * */
    TOK_SLASH,    /* / */
    TOK_CARET,    /* ^ */
    TOK_EQ,       /* = */
    TOK_LPAREN,   /* ( */
    TOK_RPAREN,   /* ) */
    TOK_LBRACKET, /* [ */
    TOK_RBRACKET, /* ] */
    TOK_COMMA,    /* , */
    TOK_EOF,      /* 结束 */
    TOK_ERROR     /* 非法字符 */
} TokenType;

typedef struct {
    TokenType type;
    long long ival;
    char *sval;    /* TOK_IDENT / TOK_REAL / TOK_INT 溢出时的原文 */
    int line, col;
} Token;

typedef struct {
    Token *toks;
    int n, cap;
} TokenList;

TokenList *lex(const char *src);
void tokenlist_free(TokenList *tl);
void tokenlist_print(const TokenList *tl);

#endif