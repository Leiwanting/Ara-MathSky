/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* parser.c - 递归下降解析器 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "parser.h"
#include "number.h"

#include "cleanup.h"
typedef struct {
    const TokenList *tl;
    int pos;
} Parser;

static Token *peek(Parser *P) { return (Token *)&P->tl->toks[P->pos]; }
static Token *next(Parser *P) { return (Token *)&P->tl->toks[P->pos++]; }

static void error(Parser *P, const char *msg) {
    Token *t = peek(P);
    fprintf(stderr, "line %d, col %d: %s\n", t->line, t->col, msg);
}

static Node *parse_expr(Parser *P);
static Node *parse_unary(Parser *P);

static Node **parse_elem_list(Parser *P, int *count_out) {
    Node **elems = NULL;
    int n = 0, cap = 0;
    if (peek(P)->type != TOK_RBRACKET) {
        while (1) {
            if (n == cap) {
                cap = cap ? cap * 2 : 4;
                elems = xrealloc(elems, cap * sizeof(Node *));
            }
            Node *a = parse_expr(P);
            if (!a) {
                for (int i = 0; i < n; i++) node_free(elems[i]);
                cleanup_free(elems);
                *count_out = 0;
                return NULL;
            }
            elems[n++] = a;
            if (peek(P)->type == TOK_COMMA) { next(P); continue; }
            break;
        }
    }
    *count_out = n;
    return elems;
}

static Node *parse_vector(Parser *P) {
    next(P);
    int n = 0;
    Node **elems = parse_elem_list(P, &n);
    if (!elems) return NULL;
    if (peek(P)->type != TOK_RBRACKET) {
        error(P, "向量缺少 ']'");
        for (int i = 0; i < n; i++) node_free(elems[i]);
        cleanup_free(elems);
        return NULL;
    }
    next(P);
    if (n == 0) {
        error(P, "空向量不允许");
        cleanup_free(elems);
        return NULL;
    }
    return node_vector(elems, n);
}

static Node *parse_matrix(Parser *P) {
    next(P);
    Node **rows = NULL;
    int nrows = 0, cap = 0;
    while (1) {
        if (peek(P)->type != TOK_LBRACKET) {
            error(P, "矩阵的每一行必须是 [ ... ]");
            for (int i = 0; i < nrows; i++) node_free(rows[i]);
            cleanup_free(rows);
            return NULL;
        }
        Node *row = parse_vector(P);
        if (!row) {
            for (int i = 0; i < nrows; i++) node_free(rows[i]);
            cleanup_free(rows);
            return NULL;
        }
        if (nrows == cap) {
            cap = cap ? cap * 2 : 4;
            rows = xrealloc(rows, cap * sizeof(Node *));
        }
        rows[nrows++] = row;
        if (peek(P)->type == TOK_COMMA) { next(P); continue; }
        break;
    }
    if (peek(P)->type != TOK_RBRACKET) {
        error(P, "矩阵缺少 ']'");
        for (int i = 0; i < nrows; i++) node_free(rows[i]);
        cleanup_free(rows);
        return NULL;
    }
    next(P);
    if (nrows == 0) {
        error(P, "空矩阵不允许");
        cleanup_free(rows);
        return NULL;
    }
    int ncols = rows[0]->list.n;
    for (int i = 1; i < nrows; i++) {
        if (rows[i]->list.n != ncols) {
            error(P, "矩阵各行的列数必须一致");
            for (int j = 0; j < nrows; j++) node_free(rows[j]);
            cleanup_free(rows);
            return NULL;
        }
    }
    return node_matrix(rows, nrows);
}

static Node *parse_bracket(Parser *P) {
    if (P->tl->toks[P->pos + 1].type == TOK_LBRACKET) {
        return parse_matrix(P);
    }
    return parse_vector(P);
}

static Node *parse_primary(Parser *P) {
    Token *t = peek(P);
    switch (t->type) {
        case TOK_INT: {
            next(P);
            if (t->sval) {
                Rational r;
                rat_init(r);
                rat_from_str(r, t->sval);
                Node *n = node_rat(r);
                rat_clear(r);
                return n;
            }
            return node_int(t->ival);
        }
        case TOK_REAL: {
            next(P);
            /* "1.25" -> "125/100"，交给 GMP 约分，保持精确 */
            const char *p = t->sval;
            int ndigits = 0;
            for (const char *q = p; *q; q++) {
                if (*q == '.') break;
                ndigits++;
            }
            int frac = (int)strlen(p) - ndigits - 1;
            if (frac < 0 || frac > 1000) {
                error(P, "小数位数过多");
                return NULL;
            }
            size_t need = strlen(p) + (size_t)frac + 4;
            char *buf = cleanup_alloc(need);
            if (!buf) return NULL;
            int w = 0;
            for (const char *q = p; *q; q++) if (*q != '.') buf[w++] = *q;
            buf[w++] = '/';
            buf[w++] = '1';
            for (int k = 0; k < frac; k++) buf[w++] = '0';
            buf[w] = 0;
            Rational r;
            rat_init(r);
            rat_from_str(r, buf);
            cleanup_free(buf);
            Node *n = node_rat(r);
            rat_clear(r);
            return n;
        }
        case TOK_LBRACKET:
            return parse_bracket(P);
        case TOK_IDENT: {
            char *name = cleanup_strdup(t->sval);
            next(P);
            if (peek(P)->type == TOK_LPAREN) {
                next(P);
                Node **args = NULL;
                int n = 0, cap = 0;
                if (peek(P)->type != TOK_RPAREN) {
                    while (1) {
                        if (n == cap) {
                            cap = cap ? cap * 2 : 4;
                            args = xrealloc(args, cap * sizeof(Node *));
                        }
                        Node *a = parse_expr(P);
                        if (!a) {
                            for (int i = 0; i < n; i++) node_free(args[i]);
                            cleanup_free(args); cleanup_free(name);
                            return NULL;
                        }
                        args[n++] = a;
                        if (peek(P)->type == TOK_COMMA) { next(P); continue; }
                        break;
                    }
                }
                if (peek(P)->type != TOK_RPAREN) {
                    error(P, "函数调用缺少 ')'");
                    for (int i = 0; i < n; i++) node_free(args[i]);
                    cleanup_free(args); cleanup_free(name);
                    return NULL;
                }
                next(P);

                if (is_builtin_func(name) && n == 1) {
                    Node *f = node_func(name, args[0]);
                    cleanup_free(args); cleanup_free(name);
                    return f;
                }

                Node *c = node_call(name, args, n);
                cleanup_free(name);
                return c;
            }
            if (is_builtin_const(name)) {
                Node *c = node_const(name);
                cleanup_free(name);
                return c;
            }
            Node *s = node_sym(name);
            cleanup_free(name);
            return s;
        }
        case TOK_LPAREN: {
            next(P);
            Node *e = parse_expr(P);
            if (peek(P)->type != TOK_RPAREN) {
                error(P, "缺少 ')'");
                node_free(e);
                return NULL;
            }
            next(P);
            return e;
        }
        default:
            error(P, "期望数字、标识符、'[' 或 '('");
            return NULL;
    }
}

static Node *parse_power(Parser *P) {
    Node *base = parse_primary(P);
    if (!base) return NULL;
    if (peek(P)->type == TOK_CARET) {
        next(P);
        Node *exp = parse_unary(P);
        if (!exp) { node_free(base); return NULL; }
        return node_pow(base, exp);
    }
    return base;
}

static Node *parse_unary(Parser *P) {
    Token *t = peek(P);
    if (t->type == TOK_MINUS) {
        next(P);
        Node *a = parse_unary(P);
        if (!a) return NULL;
        return node_neg(a);
    }
    if (t->type == TOK_PLUS) {
        next(P);
        return parse_unary(P);
    }
    return parse_power(P);
}

static Node *parse_multiplicative(Parser *P) {
    Node *left = parse_unary(P);
    if (!left) return NULL;
    while (1) {
        TokenType t = peek(P)->type;
        if (t == TOK_STAR) {
            next(P);
            Node *right = parse_unary(P);
            if (!right) { node_free(left); return NULL; }
            left = node_mul(left, right);
        } else if (t == TOK_SLASH) {
            next(P);
            Node *right = parse_unary(P);
            if (!right) { node_free(left); return NULL; }
            left = node_mul(left, node_pow(right, node_int(-1)));
        } else if (t == TOK_IDENT || t == TOK_LPAREN || t == TOK_LBRACKET) {
            Node *right = parse_unary(P);
            if (!right) { node_free(left); return NULL; }
            left = node_mul(left, right);
        } else {
            break;
        }
    }
    return left;
}

static Node *parse_additive(Parser *P) {
    Node *left = parse_multiplicative(P);
    if (!left) return NULL;
    while (1) {
        TokenType t = peek(P)->type;
        if (t == TOK_PLUS) {
            next(P);
            Node *right = parse_multiplicative(P);
            if (!right) { node_free(left); return NULL; }
            left = node_add(left, right);
        } else if (t == TOK_MINUS) {
            next(P);
            Node *right = parse_multiplicative(P);
            if (!right) { node_free(left); return NULL; }
            left = node_add(left, node_neg(right));
        } else {
            break;
        }
    }
    return left;
}

static Node *parse_expr(Parser *P) {
    Node *left = parse_additive(P);
    if (!left) return NULL;
    if (peek(P)->type == TOK_EQ) {
        next(P);
        Node *right = parse_additive(P);
        if (!right) { node_free(left); return NULL; }
        return node_eq(left, right);
    }
    return left;
}

Node *parse(const TokenList *tl) {
    Parser P = { tl, 0 };

    if (P.tl->toks[P.pos].type == TOK_IDENT &&
        P.tl->toks[P.pos + 1].type == TOK_LPAREN) {
        int save = P.pos;
        P.pos += 2;
        int depth = 1;
        while (P.tl->toks[P.pos].type != TOK_EOF) {
            if (P.tl->toks[P.pos].type == TOK_LPAREN) depth++;
            else if (P.tl->toks[P.pos].type == TOK_RPAREN) {
                depth--;
                if (depth == 0) break;
            }
            P.pos++;
        }
        if (P.tl->toks[P.pos].type == TOK_RPAREN &&
            P.tl->toks[P.pos + 1].type == TOK_EQ) {
            P.pos = save;
            char *name = cleanup_strdup(P.tl->toks[P.pos].sval);

            if (is_builtin_func(name)) {
                fprintf(stderr, "错误：不能重定义内置函数 '%s'\n", name);
                cleanup_free(name);
                return NULL;
            }

            P.pos += 2;

            if (P.tl->toks[P.pos].type == TOK_RPAREN) {
                error(&P, "函数定义不能有空的参数列表");
                cleanup_free(name);
                return NULL;
            }

            char **params = NULL;
            int nparams = 0, pcap = 0;
            while (1) {
                if (P.tl->toks[P.pos].type != TOK_IDENT) {
                    error(&P, "函数参数必须是标识符");
                    cleanup_free(name);
                    for (int i = 0; i < nparams; i++) cleanup_free(params[i]);
                    cleanup_free(params);
                    return NULL;
                }
                if (nparams == pcap) {
                    pcap = pcap ? pcap * 2 : 4;
                    params = xrealloc(params, pcap * sizeof(char *));
                }
                params[nparams++] = cleanup_strdup(P.tl->toks[P.pos].sval);
                P.pos++;
                if (P.tl->toks[P.pos].type == TOK_COMMA) { P.pos++; continue; }
                break;
            }
            if (P.tl->toks[P.pos].type != TOK_RPAREN) {
                error(&P, "参数列表缺少 ')'");
                cleanup_free(name);
                for (int i = 0; i < nparams; i++) cleanup_free(params[i]);
                cleanup_free(params);
                return NULL;
            }
            P.pos++;
            if (P.tl->toks[P.pos].type != TOK_EQ) {
                error(&P, "函数定义缺少 '='");
                cleanup_free(name);
                for (int i = 0; i < nparams; i++) cleanup_free(params[i]);
                cleanup_free(params);
                return NULL;
            }
            P.pos++;

            Node *body = parse_expr(&P);
            if (!body) {
                cleanup_free(name);
                for (int i = 0; i < nparams; i++) cleanup_free(params[i]);
                cleanup_free(params);
                return NULL;
            }
            if (peek(&P)->type != TOK_EOF) {
                error(&P, "表达式结束后有多余内容");
                node_free(body);
                cleanup_free(name);
                for (int i = 0; i < nparams; i++) cleanup_free(params[i]);
                cleanup_free(params);
                return NULL;
            }

            Node *n = node_alloc_raw();
            n->type = N_FUNC_DEF;
            n->funcdef.name = name;
            n->funcdef.params = params;
            n->funcdef.nparams = nparams;
            n->funcdef.body = body;
            return n;
        }
        P.pos = save;
    }

    if (P.tl->toks[P.pos].type == TOK_IDENT &&
        P.tl->toks[P.pos + 1].type == TOK_EQ) {
        char *name = cleanup_strdup(P.tl->toks[P.pos].sval);

        if (is_builtin_const(name)) {
            fprintf(stderr, "错误：不能给内置常量 '%s' 赋值\n", name);
            cleanup_free(name);
            return NULL;
        }

        P.pos += 2;
        Node *rhs = parse_expr(&P);
        if (!rhs) { cleanup_free(name); return NULL; }
        Node *lhs = node_sym(name);
        cleanup_free(name);
        Node *root = node_eq(lhs, rhs);
        if (peek(&P)->type != TOK_EOF) {
            error(&P, "表达式结束后有多余内容");
            node_free(root);
            return NULL;
        }
        return root;
    }

    Node *root = parse_expr(&P);
    if (!root) return NULL;
    if (peek(&P)->type != TOK_EOF) {
        error(&P, "表达式结束后有多余内容");
        node_free(root);
        return NULL;
    }
    return root;
}