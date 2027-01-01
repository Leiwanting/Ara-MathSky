/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* print.c - 打印器（普通模式 / LaTeX 模式） */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "print.h"

#include "cleanup.h"
PrintMode g_print_mode = PRINT_NORMAL;

void print_set_mode(PrintMode m) { g_print_mode = m; }
PrintMode print_get_mode(void) { return g_print_mode; }

/* ===== 通用工具 ===== */

static int prec_of(Node *n) {
    switch (n->type) {
        case N_ADD: return 1;
        case N_MUL: return 2;
        case N_POW: return 3;
        default:    return 4;
    }
}

static int need_paren(Node *child, int parent_prec, int is_right, int parent_is_pow) {
    int cp = prec_of(child);
    if (cp < parent_prec) return 1;
    if (cp == parent_prec) {
        if (parent_is_pow) return 1;
        if (is_right) return 1;
    }
    return 0;
}

static int is_number(Node *n) {
    return n->type == N_INT || n->type == N_RAT;
}

static int omit_star(Node *a, Node *b) {
    return is_number(a) && !is_number(b);
}

/* ===== 普通模式（原逻辑） ===== */

static void print_node_normal(Node *n, FILE *out);

static void print_rat_normal(FILE *out, Rational r) {
    char *s = mpq_get_str(NULL, 10, r);
    fprintf(out, "%s", s);
    cleanup_free(s);
}

static void print_mul_normal(Node *n, FILE *out) {
    Node **nums = cleanup_alloc(n->list.n * sizeof(Node *));
    Node **dens = cleanup_alloc(n->list.n * sizeof(Node *));
    int nn = 0, nd = 0;
    for (int i = 0; i < n->list.n; i++) {
        Node *c = n->list.args[i];
        if (c->type == N_POW && c->pow.exp->type == N_INT
            && c->pow.exp->i < 0) {
            dens[nd++] = c;
        } else {
            nums[nn++] = c;
        }
    }

    int start = 0;
    int omitted_one = 0;   /* 负系数恰为 -1，分子里的 1 被省略 */
    if (nn > 0) {
        Node *f0 = nums[0];
        if (f0->type == N_INT && f0->i < 0) {
            long long v = -f0->i;
            fprintf(out, "-");
            if (v == 1) { start = 1; omitted_one = 1; }
            else { fprintf(out, "%lld", v); start = 1; }
        } else if (f0->type == N_RAT && mpq_sgn(f0->r) < 0) {
            Rational r;
            mpq_init(r);
            mpq_neg(r, f0->r);
            fprintf(out, "-");
            if (mpq_cmp_ui(r, 1, 1) == 0) { start = 1; omitted_one = 1; }
            else {
                int need_p = (nn > 1 && !is_number(nums[1])
                              && mpz_cmp_ui(mpq_denref(r), 1) != 0);
                if (need_p) { fprintf(out, "("); print_rat_normal(out, r); fprintf(out, ")"); }
                else print_rat_normal(out, r);
                start = 1;
            }
            mpq_clear(r);
        } else if (f0->type == N_REAL && f0->d < 0) {
            fprintf(out, "-%.10g", -f0->d);
            start = 1;
        }
    }

    if (nn == 0) {
        fprintf(out, "1");
    } else {
        /* -1/(...) 时分子被负号整个吃掉，必须补回 1，
           否则 "-1/x" 会被打印成 "-/x" 这种非法记号。 */
        if (omitted_one && start >= nn && nd > 0) fprintf(out, "1");
        for (int i = start; i < nn; i++) {
            Node *c = nums[i];
            Node *next = (i + 1 < nn) ? nums[i + 1] : NULL;
            if (i > 0) {
                Node *prev = nums[i - 1];
                if (!omit_star(prev, c)) fprintf(out, "*");
            }
            int rat_paren = (c->type == N_RAT && i == nn - 1 && nd > 0);
            int orig_rat_paren = next && (c->type == N_RAT && !is_number(next));
            int paren = need_paren(c, 2, 1, 0);
            if (rat_paren || orig_rat_paren) fprintf(out, "(");
            if (paren) fprintf(out, "(");
            print_node_normal(c, out);
            if (paren) fprintf(out, ")");
            if (rat_paren || orig_rat_paren) fprintf(out, ")");
        }
    }

    if (nd > 0) {
        fprintf(out, "/");
        if (nd > 1) fprintf(out, "(");
        for (int i = 0; i < nd; i++) {
            if (i > 0) fprintf(out, "*");
            Node *pw = dens[i];
            Node *b = pw->pow.base;
            int pb = need_paren(b, 2, 1, 0);
            if (pb) fprintf(out, "(");
            print_node_normal(b, out);
            if (pb) fprintf(out, ")");
            long long e = -pw->pow.exp->i;
            if (e > 1) fprintf(out, "^%lld", e);
        }
        if (nd > 1) fprintf(out, ")");
    }

    cleanup_free(nums);
    cleanup_free(dens);
}

static void print_abs_normal(Node *n, FILE *out) {
    switch (n->type) {
        case N_INT:
            fprintf(out, "%lld", n->i < 0 ? -n->i : n->i);
            return;
        case N_RAT: {
            Rational r;
            mpq_init(r);
            mpq_abs(r, n->r);
            print_rat_normal(out, r);
            mpq_clear(r);
            return;
        }
        case N_REAL:
            fprintf(out, "%.10g", n->d < 0 ? -n->d : n->d);
            return;
        case N_MUL: {
            if (n->list.n < 1) { print_node_normal(n, out); return; }
            Node *f0 = n->list.args[0];
            long long iv = 0;
            Rational r;
            int have_rat = 0;
            double dv = 0;
            int kind = 0;
            if (f0->type == N_INT && f0->i < 0) { iv = -f0->i; kind = 1; }
            else if (f0->type == N_RAT && mpq_sgn(f0->r) < 0) {
                mpq_init(r); mpq_neg(r, f0->r); have_rat = 1; kind = 2;
            } else if (f0->type == N_REAL && f0->d < 0) {
                dv = -f0->d; kind = 3;
            } else {
                print_mul_normal(n, out);
                return;
            }
            if (kind == 1) {
                if (iv == 1) {
                    Node tmp;
                    tmp.type = N_MUL;
                    tmp.list.n = n->list.n - 1;
                    tmp.list.args = n->list.args + 1;
                    if (tmp.list.n == 1) print_node_normal(tmp.list.args[0], out);
                    else print_mul_normal(&tmp, out);
                } else {
                    Node **na = cleanup_alloc(n->list.n * sizeof(Node *));
                    na[0] = node_int(iv);
                    for (int i = 1; i < n->list.n; i++) na[i] = n->list.args[i];
                    Node tmp;
                    tmp.type = N_MUL;
                    tmp.list.n = n->list.n;
                    tmp.list.args = na;
                    print_mul_normal(&tmp, out);
                    node_free(na[0]);
                    cleanup_free(na);
                }
            } else if (kind == 2) {
                if (mpq_cmp_ui(r, 1, 1) == 0) {
                    Node tmp;
                    tmp.type = N_MUL;
                    tmp.list.n = n->list.n - 1;
                    tmp.list.args = n->list.args + 1;
                    if (tmp.list.n == 1) print_node_normal(tmp.list.args[0], out);
                    else print_mul_normal(&tmp, out);
                } else {
                    Node **na = cleanup_alloc(n->list.n * sizeof(Node *));
                    na[0] = node_rat(r);
                    for (int i = 1; i < n->list.n; i++) na[i] = n->list.args[i];
                    Node tmp;
                    tmp.type = N_MUL;
                    tmp.list.n = n->list.n;
                    tmp.list.args = na;
                    print_mul_normal(&tmp, out);
                    node_free(na[0]);
                    cleanup_free(na);
                }
                if (have_rat) mpq_clear(r);
            } else {
                Node **na = cleanup_alloc(n->list.n * sizeof(Node *));
                na[0] = node_real(dv);
                for (int i = 1; i < n->list.n; i++) na[i] = n->list.args[i];
                Node tmp;
                tmp.type = N_MUL;
                tmp.list.n = n->list.n;
                tmp.list.args = na;
                print_mul_normal(&tmp, out);
                node_free(na[0]);
                cleanup_free(na);
            }
            return;
        }
        default:
            print_node_normal(n, out);
            return;
    }
}

static void print_node_normal(Node *n, FILE *out) {
    if (!n) return;
    switch (n->type) {
        case N_INT: fprintf(out, "%lld", n->i); break;
        case N_RAT: print_rat_normal(out, n->r); break;
        case N_REAL: fprintf(out, "%.10g", n->d); break;
        case N_SYM: case N_CONST: fprintf(out, "%s", n->name); break;
        case N_FUNC:
            fprintf(out, "%s(", n->func.name);
            print_node_normal(n->func.arg, out);
            fprintf(out, ")");
            break;
        case N_VECTOR:
            fprintf(out, "[");
            for (int i = 0; i < n->list.n; i++) {
                if (i > 0) fprintf(out, ", ");
                print_node_normal(n->list.args[i], out);
            }
            fprintf(out, "]");
            break;
        case N_MATRIX:
            fprintf(out, "[");
            for (int i = 0; i < n->list.n; i++) {
                if (i > 0) fprintf(out, ", ");
                print_node_normal(n->list.args[i], out);
            }
            fprintf(out, "]");
            break;
        case N_ADD: {
            for (int i = 0; i < n->list.n; i++) {
                Node *c = n->list.args[i];
                int neg = 0;
                if (c->type == N_INT && c->i < 0) neg = 1;
                else if (c->type == N_RAT && mpq_sgn(c->r) < 0) neg = 1;
                else if (c->type == N_REAL && c->d < 0) neg = 1;
                else if (c->type == N_MUL && c->list.n >= 1) {
                    Node *f0 = c->list.args[0];
                    if (f0->type == N_INT && f0->i < 0) neg = 1;
                    else if (f0->type == N_RAT && mpq_sgn(f0->r) < 0) neg = 1;
                    else if (f0->type == N_REAL && f0->d < 0) neg = 1;
                }
                if (neg) {
                    if (i == 0) fprintf(out, "-");
                    else fprintf(out, " - ");
                    print_abs_normal(c, out);
                } else {
                    if (i > 0) fprintf(out, " + ");
                    int paren = need_paren(c, 1, 0, 0);
                    if (paren) fprintf(out, "(");
                    print_node_normal(c, out);
                    if (paren) fprintf(out, ")");
                }
            }
            break;
        }
        case N_MUL: print_mul_normal(n, out); break;
        case N_POW: {
            Node *b = n->pow.base;
            Node *e = n->pow.exp;
            if (e->type == N_INT && e->i < 0) {
                fprintf(out, "1/");
                int pb = need_paren(b, 2, 1, 0);
                if (pb) fprintf(out, "(");
                print_node_normal(b, out);
                if (pb) fprintf(out, ")");
                if (e->i < -1) fprintf(out, "^%lld", -e->i);
                break;
            }
            int pb = need_paren(b, 3, 0, 1);
            if (pb) fprintf(out, "(");
            print_node_normal(b, out);
            if (pb) fprintf(out, ")");
            fprintf(out, "^");
            int pe = need_paren(e, 3, 1, 0) || (e->type == N_RAT);
            if (pe) fprintf(out, "(");
            print_node_normal(e, out);
            if (pe) fprintf(out, ")");
            break;
        }
        case N_EQ:
            print_node_normal(n->eq.lhs, out);
            fprintf(out, " = ");
            print_node_normal(n->eq.rhs, out);
            break;
        case N_CALL:
            fprintf(out, "%s(", n->call.fname);
            for (int i = 0; i < n->call.n; i++) {
                if (i > 0) fprintf(out, ", ");
                print_node_normal(n->call.args[i], out);
            }
            fprintf(out, ")");
            break;
        case N_FUNC_DEF:
            fprintf(out, "%s(", n->funcdef.name);
            for (int i = 0; i < n->funcdef.nparams; i++) {
                if (i > 0) fprintf(out, ", ");
                fprintf(out, "%s", n->funcdef.params[i]);
            }
            fprintf(out, ") = ");
            print_node_normal(n->funcdef.body, out);
            break;
    }
}

/* ===== LaTeX 模式 ===== */

static void print_node_latex(Node *n, FILE *out);

static void print_rat_latex(FILE *out, Rational r) {
    if (mpq_cmp_ui(r, 1, 1) == 0) { fprintf(out, "1"); return; }
    if (mpq_cmp_si(r, -1, 1) == 0) { fprintf(out, "-1"); return; }
    if (mpz_cmp_ui(mpq_denref(r), 1) == 0) {
        char *s = mpq_get_str(NULL, 10, r);
        fprintf(out, "%s", s);
        cleanup_free(s);
        return;
    }
    char *p = mpz_get_str(NULL, 10, mpq_numref(r));
    char *q = mpz_get_str(NULL, 10, mpq_denref(r));
    fprintf(out, "\\frac{%s}{%s}", p, q);
    cleanup_free(p); cleanup_free(q);
}

/* 已知函数名 → LaTeX 命令 */
static const char *latex_func(const char *f) {
    if (strcmp(f, "sin") == 0) return "\\sin";
    if (strcmp(f, "cos") == 0) return "\\cos";
    if (strcmp(f, "tan") == 0) return "\\tan";
    if (strcmp(f, "asin") == 0) return "\\arcsin";
    if (strcmp(f, "acos") == 0) return "\\arccos";
    if (strcmp(f, "atan") == 0) return "\\arctan";
    if (strcmp(f, "sinh") == 0) return "\\sinh";
    if (strcmp(f, "cosh") == 0) return "\\cosh";
    if (strcmp(f, "tanh") == 0) return "\\tanh";
    if (strcmp(f, "exp") == 0) return "\\exp";
    if (strcmp(f, "log") == 0 || strcmp(f, "ln") == 0) return "\\ln";
    if (strcmp(f, "abs") == 0) return "\\left|";
    return f;
}

/* 常量名 → LaTeX */
static const char *latex_const(const char *name) {
    if (strcmp(name, "pi") == 0) return "\\pi";
    if (strcmp(name, "e") == 0) return "e";
    if (strcmp(name, "i") == 0) return "i";
    if (strcmp(name, "inf") == 0) return "\\infty";
    return name;
}

/* 符号名 → LaTeX（希腊字母转义） */
static const char *latex_sym(const char *name) {
    if (strcmp(name, "alpha") == 0) return "\\alpha";
    if (strcmp(name, "beta") == 0) return "\\beta";
    if (strcmp(name, "gamma") == 0) return "\\gamma";
    if (strcmp(name, "delta") == 0) return "\\delta";
    if (strcmp(name, "epsilon") == 0) return "\\epsilon";
    if (strcmp(name, "varepsilon") == 0) return "\\varepsilon";
    if (strcmp(name, "zeta") == 0) return "\\zeta";
    if (strcmp(name, "eta") == 0) return "\\eta";
    if (strcmp(name, "theta") == 0) return "\\theta";
    if (strcmp(name, "vartheta") == 0) return "\\vartheta";
    if (strcmp(name, "iota") == 0) return "\\iota";
    if (strcmp(name, "kappa") == 0) return "\\kappa";
    if (strcmp(name, "lambda") == 0) return "\\lambda";
    if (strcmp(name, "mu") == 0) return "\\mu";
    if (strcmp(name, "nu") == 0) return "\\nu";
    if (strcmp(name, "xi") == 0) return "\\xi";
    if (strcmp(name, "omicron") == 0) return "o";
    if (strcmp(name, "pi") == 0) return "\\pi";
    if (strcmp(name, "varpi") == 0) return "\\varpi";
    if (strcmp(name, "rho") == 0) return "\\rho";
    if (strcmp(name, "varrho") == 0) return "\\varrho";
    if (strcmp(name, "sigma") == 0) return "\\sigma";
    if (strcmp(name, "varsigma") == 0) return "\\varsigma";
    if (strcmp(name, "tau") == 0) return "\\tau";
    if (strcmp(name, "upsilon") == 0) return "\\upsilon";
    if (strcmp(name, "phi") == 0) return "\\phi";
    if (strcmp(name, "varphi") == 0) return "\\varphi";
    if (strcmp(name, "chi") == 0) return "\\chi";
    if (strcmp(name, "psi") == 0) return "\\psi";
    if (strcmp(name, "omega") == 0) return "\\omega";
    return name;
}

static void print_mul_latex(Node *n, FILE *out) {
    Node **nums = cleanup_alloc(n->list.n * sizeof(Node *));
    Node **dens = cleanup_alloc(n->list.n * sizeof(Node *));
    int nn = 0, nd = 0;
    for (int i = 0; i < n->list.n; i++) {
        Node *c = n->list.args[i];
        if (c->type == N_POW && c->pow.exp->type == N_INT
            && c->pow.exp->i < 0) {
            dens[nd++] = c;
        } else {
            nums[nn++] = c;
        }
    }

    if (nd > 0) fprintf(out, "\\frac{");
    if (nn == 0) {
        fprintf(out, "1");
    } else {
        for (int i = 0; i < nn; i++) {
            Node *c = nums[i];
            if (i > 0) {
                if (is_number(nums[i - 1]) && !is_number(c)) {
                    /* 隐式乘法：数字后跟符号 */
                } else {
                    fprintf(out, " \\cdot ");
                }
            }
            int paren = need_paren(c, 2, 1, 0);
            if (paren) fprintf(out, "\\left(");
            print_node_latex(c, out);
            if (paren) fprintf(out, "\\right)");
        }
    }

    if (nd > 0) {
        fprintf(out, "}{");
        for (int i = 0; i < nd; i++) {
            if (i > 0) fprintf(out, " \\cdot ");
            Node *pw = dens[i];
            Node *b = pw->pow.base;
            int pb = need_paren(b, 2, 1, 0);
            if (pb) fprintf(out, "\\left(");
            print_node_latex(b, out);
            if (pb) fprintf(out, "\\right)");
            long long e = -pw->pow.exp->i;
            if (e > 1) fprintf(out, "^{%lld}", e);
        }
        fprintf(out, "}");
    }

    cleanup_free(nums);
    cleanup_free(dens);
}

static void print_node_latex(Node *n, FILE *out) {
    if (!n) return;
    switch (n->type) {
        case N_INT:
            fprintf(out, "%lld", n->i);
            break;
        case N_RAT:
            print_rat_latex(out, n->r);
            break;
        case N_REAL:
            fprintf(out, "%.10g", n->d);
            break;
        case N_SYM:
            fprintf(out, "%s", latex_sym(n->name));
            break;
        case N_CONST:
            fprintf(out, "%s", latex_const(n->name));
            break;
        case N_FUNC: {
            const char *name = n->func.name;
            if (strcmp(name, "abs") == 0) {
                fprintf(out, "\\left|");
                print_node_latex(n->func.arg, out);
                fprintf(out, "\\right|");
            } else if (strcmp(name, "sqrt") == 0) {
                fprintf(out, "\\sqrt{");
                print_node_latex(n->func.arg, out);
                fprintf(out, "}");
            } else {
                fprintf(out, "%s\\left(", latex_func(name));
                print_node_latex(n->func.arg, out);
                fprintf(out, "\\right)");
            }
            break;
        }
        case N_VECTOR: {
            fprintf(out, "\\begin{pmatrix}");
            for (int i = 0; i < n->list.n; i++) {
                if (i > 0) fprintf(out, " \\\\ ");
                print_node_latex(n->list.args[i], out);
            }
            fprintf(out, "\\end{pmatrix}");
            break;
        }
        case N_MATRIX: {
            fprintf(out, "\\begin{pmatrix}");
            for (int i = 0; i < n->list.n; i++) {
                if (i > 0) fprintf(out, " \\\\ ");
                Node *row = n->list.args[i];
                for (int j = 0; j < row->list.n; j++) {
                    if (j > 0) fprintf(out, " & ");
                    print_node_latex(row->list.args[j], out);
                }
            }
            fprintf(out, "\\end{pmatrix}");
            break;
        }
        case N_ADD: {
            for (int i = 0; i < n->list.n; i++) {
                Node *c = n->list.args[i];
                int neg = 0;
                if (c->type == N_INT && c->i < 0) neg = 1;
                else if (c->type == N_RAT && mpq_sgn(c->r) < 0) neg = 1;
                else if (c->type == N_REAL && c->d < 0) neg = 1;
                else if (c->type == N_MUL && c->list.n >= 1) {
                    Node *f0 = c->list.args[0];
                    if (f0->type == N_INT && f0->i < 0) neg = 1;
                    else if (f0->type == N_RAT && mpq_sgn(f0->r) < 0) neg = 1;
                    else if (f0->type == N_REAL && f0->d < 0) neg = 1;
                }
                if (neg) {
                    if (i == 0) fprintf(out, "-");
                    else fprintf(out, " - ");
                    if (c->type == N_INT) fprintf(out, "%lld", -c->i);
                    else if (c->type == N_RAT) {
                        Rational r;
                        mpq_init(r); mpq_abs(r, c->r);
                        print_rat_latex(out, r); mpq_clear(r);
                    } else if (c->type == N_REAL) fprintf(out, "%.10g", -c->d);
                    else if (c->type == N_MUL) {
                        Node *f0 = c->list.args[0];
                        if (f0->type == N_INT) {
                            long long v = -f0->i;
                            if (v == 1) {
                                Node tmp;
                                tmp.type = N_MUL;
                                tmp.list.n = c->list.n - 1;
                                tmp.list.args = c->list.args + 1;
                                if (tmp.list.n == 1) print_node_latex(tmp.list.args[0], out);
                                else print_mul_latex(&tmp, out);
                            } else {
                                fprintf(out, "%lld", v);
                                for (int k = 1; k < c->list.n; k++) {
                                    if (is_number(c->list.args[k - 1]) && !is_number(c->list.args[k])) {}
                                    else fprintf(out, " \\cdot ");
                                    print_node_latex(c->list.args[k], out);
                                }
                            }
                        } else {
                            print_node_latex(c, out);
                        }
                    }
                } else {
                    if (i > 0) fprintf(out, " + ");
                    int paren = need_paren(c, 1, 0, 0);
                    if (paren) fprintf(out, "\\left(");
                    print_node_latex(c, out);
                    if (paren) fprintf(out, "\\right)");
                }
            }
            break;
        }
        case N_MUL:
            print_mul_latex(n, out);
            break;
        case N_POW: {
            Node *b = n->pow.base;
            Node *e = n->pow.exp;
            if (e->type == N_INT && e->i < 0) {
                fprintf(out, "\\frac{1}{");
                int pb = need_paren(b, 2, 1, 0);
                if (pb) fprintf(out, "\\left(");
                print_node_latex(b, out);
                if (pb) fprintf(out, "\\right)");
                if (e->i < -1) fprintf(out, "^{%lld}", -e->i);
                fprintf(out, "}");
                break;
            }
            int pb = need_paren(b, 3, 0, 1);
            if (pb) fprintf(out, "\\left(");
            print_node_latex(b, out);
            if (pb) fprintf(out, "\\right)");
            fprintf(out, "^{");
            print_node_latex(e, out);
            fprintf(out, "}");
            break;
        }
        case N_EQ:
            print_node_latex(n->eq.lhs, out);
            fprintf(out, " = ");
            print_node_latex(n->eq.rhs, out);
            break;
        case N_CALL:
            fprintf(out, "%s\\left(", n->call.fname);
            for (int i = 0; i < n->call.n; i++) {
                if (i > 0) fprintf(out, ", ");
                print_node_latex(n->call.args[i], out);
            }
            fprintf(out, "\\right)");
            break;
        case N_FUNC_DEF:
            fprintf(out, "%s\\left(", n->funcdef.name);
            for (int i = 0; i < n->funcdef.nparams; i++) {
                if (i > 0) fprintf(out, ", ");
                fprintf(out, "%s", n->funcdef.params[i]);
            }
            fprintf(out, "\\right) = ");
            print_node_latex(n->funcdef.body, out);
            break;
    }
}

/* ===== 分派 ===== */

static void print_node(Node *n, FILE *out) {
    if (g_print_mode == PRINT_LATEX)
        print_node_latex(n, out);
    else
        print_node_normal(n, out);
}

void print_expr(Node *n) {
    print_node(n, stdout);
    printf("\n");
}

char *expr_to_str(Node *n) {
    char *buf = NULL;
    size_t sz = 0;
    FILE *f = open_memstream(&buf, &sz);
    if (!f) return NULL;
    print_node(n, f);
    fclose(f);
    return buf;
}