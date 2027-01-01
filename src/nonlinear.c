/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* nonlinear.c - 非线性方程组的代入消元（v2.2）
 *
 * 思路：v2.1 的 solve_system 把 diff(F_i, v_j) 直接塞进线性方程组，
 * 遇到非线性时会算出「含 x、y 自身的系数」这种垃圾结果并且不报错。
 * v2.2 改成：
 *   - 从某个方程里解出一个变量（复用 solve，能精确就精确）
 *   - 代入其余方程，清掉分母，继续递归
 *   - 递归到没有变量时，检查化简后是否全部为 0，并去重
 *
 * 这是代入消元而非完备的 Gröbner 基；对高次/超越方程会如实报
 * 「无解或超出能力」，而不是给一个看似合理的错误答案。
 */
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <setjmp.h>
#include "nonlinear.h"
#include "number.h"
#include "solve.h"
#include "simplify.h"
#include "expand.h"
#include "poly.h"
#include "error.h"
#include "cleanup.h"

#define MAX_SOLS 32
#define MAX_DEPTH 8
#define MAX_CAND 8
#define MAX_DENOMS 16

static Node *subst_var(Node *n, const char *var, Node *val) {
    if (!n) return NULL;
    switch (n->type) {
        case N_SYM:
            if (strcmp(n->name, var) == 0) return node_clone(val);
            return node_sym(n->name);
        case N_INT: return node_int(n->i);
        case N_RAT: return node_rat(n->r);
        case N_REAL: return node_real(n->d);
        case N_CONST: return node_const(n->name);
        case N_FUNC:
            return node_func(n->func.name,
                             subst_var(n->func.arg, var, val));
        case N_ADD: case N_MUL: case N_VECTOR: case N_MATRIX: {
            Node **args = xrealloc(NULL, n->list.n * sizeof(Node *));
            for (int i = 0; i < n->list.n; i++)
                args[i] = subst_var(n->list.args[i], var, val);
            Node *r = node_alloc_raw();
            r->type = n->type;
            r->list.args = args;
            r->list.n = n->list.n;
            return r;
        }
        case N_POW:
            return node_pow(subst_var(n->pow.base, var, val),
                            subst_var(n->pow.exp, var, val));
        case N_EQ:
            return node_eq(subst_var(n->eq.lhs, var, val),
                           subst_var(n->eq.rhs, var, val));
        case N_CALL: {
            Node **args = xrealloc(NULL, n->call.n * sizeof(Node *));
            for (int i = 0; i < n->call.n; i++)
                args[i] = subst_var(n->call.args[i], var, val);
            return node_call(n->call.fname, args, n->call.n);
        }
        case N_FUNC_DEF: return NULL;
    }
    return NULL;
}

static int has_var(Node *n, const char *var) {
    if (!n) return 0;
    switch (n->type) {
        case N_SYM: return strcmp(n->name, var) == 0;
        case N_INT: case N_RAT: case N_REAL: case N_CONST: return 0;
        case N_FUNC: return has_var(n->func.arg, var);
        case N_ADD: case N_MUL: case N_VECTOR: case N_MATRIX:
            for (int i = 0; i < n->list.n; i++)
                if (has_var(n->list.args[i], var)) return 1;
            return 0;
        case N_POW: return has_var(n->pow.base, var) || has_var(n->pow.exp, var);
        case N_EQ: return has_var(n->eq.lhs, var) || has_var(n->eq.rhs, var);
        case N_CALL:
            for (int i = 0; i < n->call.n; i++)
                if (has_var(n->call.args[i], var)) return 1;
            return 0;
        case N_FUNC_DEF: return has_var(n->funcdef.body, var);
    }
    return 0;
}

/* 收集 a^-1 的底数（用于清分母） */
static void collect_denoms(Node *n, Node **out, int *nb) {
    if (!n || *nb >= MAX_DENOMS) return;
    if (n->type == N_POW && n->pow.exp->type == N_INT
        && n->pow.exp->i < 0) {
        out[(*nb)++] = n->pow.base;
    }
    switch (n->type) {
        case N_FUNC: collect_denoms(n->func.arg, out, nb); break;
        case N_ADD: case N_MUL: case N_VECTOR: case N_MATRIX:
            for (int i = 0; i < n->list.n; i++)
                collect_denoms(n->list.args[i], out, nb);
            break;
        case N_POW:
            collect_denoms(n->pow.base, out, nb);
            collect_denoms(n->pow.exp, out, nb);
            break;
        case N_EQ:
            collect_denoms(n->eq.lhs, out, nb);
            collect_denoms(n->eq.rhs, out, nb);
            break;
        case N_CALL:
            for (int i = 0; i < n->call.n; i++)
                collect_denoms(n->call.args[i], out, nb);
            break;
        default: break;
    }
}

/* 吃掉 F，返回清掉分母后的新树 */
static Node *clear_denoms(Node *F) {
    Node *bases[MAX_DENOMS];
    int nb = 0;
    collect_denoms(F, bases, &nb);
    if (nb == 0) return F;
    Node *m = node_int(1);
    for (int i = 0; i < nb; i++) m = node_mul(m, node_clone(bases[i]));
    return simplify(node_mul(F, m));
}

/* 试探解一个方程：solve 内部可能抛错，用局部 jmp_buf 兜住并静默 */
static Node *try_solve(Node *F, const char *v) {
    jmp_buf saved, local;
    memcpy(&saved, &g_error_jmp, sizeof(jmp_buf));
    volatile int old_silent = g_error_silent;
    /* 这里是嵌套的 setjmp：solve 抛错时只清理本次试探产生的临时数值，
     * 不能把外层栈帧里仍活着的 mpq_t / mpfr_t 一起清掉。 */
    int mark = cleanup_mark();
    cleanup_set_protect(mark);
    Node *res = NULL;
    g_error_silent = 1;
    if (setjmp(local) == 0) {
        memcpy(&g_error_jmp, &local, sizeof(jmp_buf));
        Node *eq = node_eq(node_clone(F), node_int(0));
        res = solve(eq, v);
        node_free(eq);
    } else {
        res = NULL;
    }
    memcpy(&g_error_jmp, &saved, sizeof(jmp_buf));
    cleanup_set_protect(0);
    g_error_silent = old_silent;
    return res;
}

/* 只尝试「关于该变量确实是 1..3 次多项式」的方程，
 * 避免把 sin(x)=0 这种超越方程交给 solve 后得到半截答案 */
static int polynomial_in(Node *F, const char *v) {
    Node *e = expand(node_clone(F));
    if (!e) return 0;
    e = simplify(e);
    Poly *P = poly_from_expr(e, v);
    int deg = P ? P->degree : -1;
    if (P) poly_free(P);
    node_free(e);
    return deg >= 1 && deg <= 3;
}

/* 纯数值表达式求值：精确化简对无理根可能化不到 0，用数值残差兜底 */
static int num_eval(Node *n, double *out) {
    if (!n) return 0;
    switch (n->type) {
        case N_INT: *out = (double)n->i; return 1;
        case N_RAT: *out = mpq_get_d(n->r); return 1;
        case N_REAL: *out = n->d; return 1;
        case N_CONST:
            if (strcmp(n->name, "pi") == 0) { *out = M_PI; return 1; }
            if (strcmp(n->name, "e") == 0)  { *out = M_E;  return 1; }
            return 0;                       /* i：复数残差暂不判 */
        case N_SYM: return 0;
        case N_ADD: case N_MUL: {
            double acc = n->type == N_ADD ? 0.0 : 1.0;
            for (int i = 0; i < n->list.n; i++) {
                double v;
                if (!num_eval(n->list.args[i], &v)) return 0;
                if (n->type == N_ADD) acc += v; else acc *= v;
            }
            *out = acc;
            return 1;
        }
        case N_POW: {
            double b, e;
            if (!num_eval(n->pow.base, &b) || !num_eval(n->pow.exp, &e)) return 0;
            if (b < 0 && e != floor(e)) return 0;
            *out = pow(b, e);
            return 1;
        }
        case N_FUNC: {
            double a;
            if (!num_eval(n->func.arg, &a)) return 0;
            const char *f = n->func.name;
            if (strcmp(f, "sin") == 0) *out = sin(a);
            else if (strcmp(f, "cos") == 0) *out = cos(a);
            else if (strcmp(f, "tan") == 0) *out = tan(a);
            else if (strcmp(f, "sqrt") == 0) { if (a < 0) return 0; *out = sqrt(a); }
            else if (strcmp(f, "exp") == 0) *out = exp(a);
            else if (strcmp(f, "log") == 0 || strcmp(f, "ln") == 0) {
                if (a <= 0) return 0;
                *out = log(a);
            }
            else if (strcmp(f, "abs") == 0) *out = fabs(a);
            else if (strcmp(f, "atan") == 0) *out = atan(a);
            else if (strcmp(f, "asin") == 0) *out = asin(a);
            else if (strcmp(f, "acos") == 0) *out = acos(a);
            else if (strcmp(f, "sinh") == 0) *out = sinh(a);
            else if (strcmp(f, "cosh") == 0) *out = cosh(a);
            else if (strcmp(f, "tanh") == 0) *out = tanh(a);
            else if (strcmp(f, "sign") == 0) *out = a > 0 ? 1 : (a < 0 ? -1 : 0);
            else return 0;
            return 1;
        }
        default: return 0;
    }
}

typedef struct {
    char **vars;
    int nvar;
    Node **sols;
    int nsols, cap;
} Ctx;

static int sol_signature(Node *sol, double *sig, int maxn) {
    if (sol->type != N_VECTOR || sol->list.n > maxn) return 0;
    for (int j = 0; j < sol->list.n; j++) {
        Node *e = sol->list.args[j];
        if (e->type != N_EQ || !num_eval(e->eq.rhs, &sig[j])) return 0;
    }
    return 1;
}

static void push_sol(Ctx *ctx, Node *sol) {
    /* 不同消元路径会给出形式不同但等价的 rhs，先统一展开化简 */
    if (sol->type == N_VECTOR) {
        for (int j = 0; j < sol->list.n; j++) {
            Node *e = sol->list.args[j];
            if (e->type != N_EQ) continue;
            Node *v = expand(node_clone(e->eq.rhs));
            if (v) {
                v = simplify(v);
                node_free(e->eq.rhs);
                e->eq.rhs = v;
            }
        }
    }

    for (int i = 0; i < ctx->nsols; i++)
        if (node_same(ctx->sols[i], sol)) { node_free(sol); return; }

    /* 结构不同但数值相同（如 √17 的两种写法）也视为同一组解 */
    double a[16], b[16];
    int na = sol_signature(sol, a, 16);
    if (na) {
        for (int i = 0; i < ctx->nsols; i++) {
            if (!sol_signature(ctx->sols[i], b, 16)) continue;
            int same = 1;
            for (int j = 0; j < sol->list.n; j++) {
                double scale = 1.0 + fabs(a[j]) + fabs(b[j]);
                if (fabs(a[j] - b[j]) > 1e-9 * scale) { same = 0; break; }
            }
            if (same) { node_free(sol); return; }
        }
    }

    if (ctx->nsols == ctx->cap) {
        ctx->cap = ctx->cap ? ctx->cap * 2 : 4;
        ctx->sols = xrealloc(ctx->sols, ctx->cap * sizeof(Node *));
    }
    ctx->sols[ctx->nsols++] = sol;
}

/* 把 assign 回代成具体值，再按用户给的变量顺序输出，最后去重。
 * assign[0] 最早解出、rhs 可能含后面才解出的变量，因此从后往前代入。 */
static void record_solution(Ctx *ctx, Node **cur, int nF,
                            Node **assign, int nassign) {
    for (int i = 0; i < nF; i++) {
        Node *t = simplify(node_clone(cur[i]));
        int zero = node_is_zero(t);
        if (!zero) {
            double v;
            if (num_eval(t, &v) && fabs(v) < 1e-8 * (1.0 + fabs(v)))
                zero = 1;
        }
        node_free(t);
        if (!zero) return;      /* 增根或未消干净，丢弃 */
    }

    Node **eqs = xrealloc(NULL, nassign * sizeof(Node *));
    for (int k = 0; k < nassign; k++) eqs[k] = node_clone(assign[k]);
    for (int k = nassign - 1; k >= 0; k--) {
        for (int j = nassign - 1; j > k; j--) {
            Node *s = subst_var(eqs[k]->eq.rhs,
                                eqs[j]->eq.lhs->name, eqs[j]->eq.rhs);
            node_free(eqs[k]->eq.rhs);
            eqs[k]->eq.rhs = simplify(s);
        }
    }

    Node **elems = xrealloc(NULL, ctx->nvar * sizeof(Node *));
    for (int v = 0; v < ctx->nvar; v++) {
        Node *val = NULL;
        for (int k = 0; k < nassign; k++) {
            if (strcmp(eqs[k]->eq.lhs->name, ctx->vars[v]) == 0) {
                val = node_clone(eqs[k]->eq.rhs);
                break;
            }
        }
        if (!val) {     /* 不该发生：变量没被解出 */
            for (int t = 0; t < v; t++) node_free(elems[t]);
            cleanup_free(elems);
            for (int k = 0; k < nassign; k++) node_free(eqs[k]);
            cleanup_free(eqs);
            return;
        }
        elems[v] = node_eq(node_sym(ctx->vars[v]), val);
    }
    for (int k = 0; k < nassign; k++) node_free(eqs[k]);
    cleanup_free(eqs);
    push_sol(ctx, node_vector(elems, ctx->nvar));
}

static void rec(Ctx *ctx, Node **cur, int nF,
                int *active, int nactive,
                Node **assign, int nassign, int depth) {
    if (ctx->nsols >= MAX_SOLS || depth > MAX_DEPTH) return;

    if (nactive == 0) {
        record_solution(ctx, cur, nF, assign, nassign);
        return;
    }

    for (int ii = 0; ii < nF; ii++) {
        for (int jj = 0; jj < nactive; jj++) {
            if (ctx->nsols >= MAX_SOLS) return;
            int vidx = active[jj];
            const char *v = ctx->vars[vidx];
            if (!has_var(cur[ii], v)) continue;
            if (!polynomial_in(cur[ii], v)) continue;

            Node *roots = try_solve(cur[ii], v);
            if (!roots || roots->type != N_VECTOR) {
                if (roots) node_free(roots);
                continue;
            }

            int ncand = roots->list.n > MAX_CAND ? MAX_CAND : roots->list.n;
            for (int c = 0; c < ncand; c++) {
                Node *entry = roots->list.args[c];
                if (entry->type != N_EQ) continue;
                Node *val = entry->eq.rhs;
                if (has_var(val, v)) continue;   /* 不该出现，防御 */

                Node **next = xrealloc(NULL, nF * sizeof(Node *));
                for (int i = 0; i < nF; i++) {
                    Node *s = subst_var(cur[i], v, val);
                    s = simplify(s);
                    next[i] = clear_denoms(s);
                }

                int *nact = xrealloc(NULL, (nactive - 1) * sizeof(int));
                int p = 0;
                for (int j = 0; j < nactive; j++)
                    if (j != jj) nact[p++] = active[j];

                Node **na = xrealloc(NULL, (nassign + 1) * sizeof(Node *));
                for (int k = 0; k < nassign; k++)
                    na[k] = node_clone(assign[k]);
                na[nassign] = node_eq(node_sym(v), node_clone(val));

                rec(ctx, next, nF, nact, nactive - 1,
                    na, nassign + 1, depth + 1);

                for (int k = 0; k <= nassign; k++) node_free(na[k]);
                cleanup_free(na);
                cleanup_free(nact);
                for (int i = 0; i < nF; i++) node_free(next[i]);
                cleanup_free(next);
            }
            node_free(roots);
        }
    }
}

Node *solve_system_nonlinear(Node *eqs, Node *vars) {
    int n = vars->list.n;
    int nF = eqs->list.n;

    Ctx ctx;
    ctx.nvar = n;
    ctx.vars = xrealloc(NULL, n * sizeof(char *));
    for (int j = 0; j < n; j++) ctx.vars[j] = vars->list.args[j]->name;
    ctx.sols = NULL;
    ctx.nsols = ctx.cap = 0;

    Node **Fs = xrealloc(NULL, nF * sizeof(Node *));
    for (int i = 0; i < nF; i++) {
        Node *eq = eqs->list.args[i];
        Fs[i] = simplify(node_add(node_clone(eq->eq.lhs),
                                  node_neg(node_clone(eq->eq.rhs))));
    }

    int *active = xrealloc(NULL, n * sizeof(int));
    for (int j = 0; j < n; j++) active[j] = j;

    rec(&ctx, Fs, nF, active, n, NULL, 0, 0);

    cleanup_free(active);
    cleanup_free(ctx.vars);
    for (int i = 0; i < nF; i++) node_free(Fs[i]);
    cleanup_free(Fs);

    if (ctx.nsols == 0) {
        error_throw("错误：非线性方程组无解，或超出代入消元的求解能力");
    }
    if (ctx.nsols == 1) {
        Node *only = ctx.sols[0];
        cleanup_free(ctx.sols);
        return only;
    }
    return node_vector(ctx.sols, ctx.nsols);
}
