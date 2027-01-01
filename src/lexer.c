/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* lexer.c - 词法分析实现 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <limits.h>
#include "lexer.h"

#include "cleanup.h"
static void push(TokenList *tl, Token t) {
    if (tl->n == tl->cap) {
        tl->cap = tl->cap ? tl->cap * 2 : 8;
        tl->toks = xrealloc(tl->toks, tl->cap * sizeof(Token));
    }
    tl->toks[tl->n++] = t;
}

TokenList *lex(const char *src) {
    TokenList *tl = cleanup_calloc(1, sizeof(TokenList));
    int i = 0, line = 1, col = 1;

    while (src[i]) {
        char c = src[i];

        if (c == ' ' || c == '\t' || c == '\r') { i++; col++; continue; }
        if (c == '\n') { i++; line++; col = 1; continue; }
        if (c == '#') {
            while (src[i] && src[i] != '\n') { i++; col++; }
            continue;
        }

        if (isdigit((unsigned char)c)) {
            int start = i;
            int startcol = col;
            /* 先扫完整数字串，小数一并扫进来（保持精确有理数） */
            while (isdigit((unsigned char)src[i])) { i++; col++; }
            int is_real = 0;
            if (src[i] == '.' && isdigit((unsigned char)src[i + 1])) {
                is_real = 1;
                i++; col++;
                while (isdigit((unsigned char)src[i])) { i++; col++; }
            }
            int len = i - start;

            Token t;
            t.line = line;
            t.col = startcol;
            t.ival = 0;
            if (is_real) {
                t.type = TOK_REAL;
                t.sval = strndup(src + start, len);
                push(tl, t);
                continue;
            }

            /* 尝试解析成 long long */
            long long v = 0;
            int overflow = 0;
            for (int k = 0; k < len; k++) {
                int d = src[start + k] - '0';
                if (v > (LLONG_MAX - d) / 10) {
                    overflow = 1;
                    break;
                }
                v = v * 10 + d;
            }

            t.type = TOK_INT;
            if (overflow) {
                t.sval = strndup(src + start, len);
            } else {
                t.sval = NULL;
                t.ival = v;
            }
            push(tl, t);
            continue;
        }

        if (isalpha((unsigned char)c) || c == '_') {
            int start = i;
            int startcol = col;
            while (isalnum((unsigned char)src[i]) || src[i] == '_') { i++; col++; }
            char *s = strndup(src + start, i - start);
            Token t = { TOK_IDENT, 0, s, line, startcol };
            push(tl, t);
            continue;
        }

        Token t = { TOK_ERROR, 0, NULL, line, col };
        switch (c) {
            case '+': t.type = TOK_PLUS;     break;
            case '-': t.type = TOK_MINUS;    break;
            case '*': t.type = TOK_STAR;     break;
            case '/': t.type = TOK_SLASH;    break;
            case '^': t.type = TOK_CARET;    break;
            case '=': t.type = TOK_EQ;       break;
            case '(': t.type = TOK_LPAREN;   break;
            case ')': t.type = TOK_RPAREN;   break;
            case '[': t.type = TOK_LBRACKET; break;
            case ']': t.type = TOK_RBRACKET; break;
            case ',': t.type = TOK_COMMA;    break;
            default:
                tokenlist_free(tl);
                error_throw("line %d, col %d: 非法字符 '%c'", line, col, c);
                break;
        }
        push(tl, t);
        i++; col++;
    }

    Token eof = { TOK_EOF, 0, NULL, line, col };
    push(tl, eof);
    return tl;
}

void tokenlist_free(TokenList *tl) {
    if (!tl) return;
    for (int i = 0; i < tl->n; i++)
        if (tl->toks[i].sval) cleanup_free(tl->toks[i].sval);
    cleanup_free(tl->toks);
    cleanup_free(tl);
}

void tokenlist_print(const TokenList *tl) {
    const char *names[] = {
        "INT", "REAL", "IDENT", "PLUS", "MINUS", "STAR", "SLASH", "CARET",
        "EQ", "LPAREN", "RPAREN", "LBRACKET", "RBRACKET", "COMMA",
        "EOF", "ERROR"
    };
    for (int i = 0; i < tl->n; i++) {
        Token *t = &tl->toks[i];
        if (t->type == TOK_INT) {
            if (t->sval)
                printf("%s(%s) ", names[t->type], t->sval);
            else
                printf("%s(%lld) ", names[t->type], t->ival);
        }
        else if (t->type == TOK_IDENT || t->type == TOK_REAL)
            printf("%s(%s) ", names[t->type], t->sval);
        else
            printf("%s ", names[t->type]);
    }
    printf("\n");
}