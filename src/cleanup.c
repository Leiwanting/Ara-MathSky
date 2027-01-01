/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* cleanup.c - 一轮计算的统一回收
 *
 * 错误用 longjmp 恢复，中间栈帧会失效。为此分三类资源处理：
 *
 *   1) Node：堆分配，双向链表登记，node_free 时摘除，一轮结束兜底释放。
 *   2) 临时 mpq_t / mpfr_t：结构体在栈上，只能在栈帧还活着时清理。
 *      error_throw 会在 longjmp 之前立刻调用 cleanup_numeric_now()；
 *      正常路径下若调用方忘了 clear，由 cleanup_round() 兜底（此时
 *      run_inner 刚返回、没有 longjmp，栈内容完好）。
 *   3) 原始 malloc/calloc/strdup/realloc 出来的指针：统一登记为 CU_RAW。
 *      xrealloc 会自动改写登记项；cleanup_free 摘除后释放；一轮结束
 *      兜底释放仍登记的项。node_dispose_shallow / node_free 也走
 *      cleanup_free，所以「挂进节点里」的数组同样会被正确摘除。
 */
#include <stdlib.h>
#include <string.h>
#include "cleanup.h"
#include "error.h"

/* ===== 节点登记（双向链表，O(1) 摘除） ===== */

static Node *g_nodes = NULL;

Node *node_alloc_raw(void) {
    Node *n = malloc(sizeof(Node));
    if (!n) error_throw("错误：内存不足");
    n->reg_prev = NULL;
    n->reg_next = g_nodes;
    n->reg_active = 1;
    if (g_nodes) g_nodes->reg_prev = n;
    g_nodes = n;
    return n;
}

void node_unregister(Node *n) {
    if (!n || !n->reg_active) return;
    n->reg_active = 0;
    if (n->reg_prev) n->reg_prev->reg_next = n->reg_next;
    else g_nodes = n->reg_next;
    if (n->reg_next) n->reg_next->reg_prev = n->reg_prev;
    n->reg_prev = n->reg_next = NULL;
}

static void detach_node_raw(Node *n) {
    switch (n->type) {
        case N_SYM: case N_CONST:
            cleanup_detach_ptr(n->name); break;
        case N_FUNC:
            cleanup_detach_ptr(n->func.name); break;
        case N_ADD: case N_MUL: case N_VECTOR: case N_MATRIX:
            cleanup_detach_ptr(n->list.args); break;
        case N_CALL:
            cleanup_detach_ptr(n->call.fname);
            cleanup_detach_ptr(n->call.args);
            break;
        case N_FUNC_DEF:
            cleanup_detach_ptr(n->funcdef.name);
            cleanup_detach_ptr(n->funcdef.params);
            for (int i = 0; i < n->funcdef.nparams; i++)
                cleanup_detach_ptr(n->funcdef.params[i]);
            break;
        default: break;
    }
}

void node_detach_tree(Node *n) {
    if (!n || !n->reg_active) return;
    node_unregister(n);
    detach_node_raw(n);
    switch (n->type) {
        case N_FUNC: node_detach_tree(n->func.arg); break;
        case N_ADD: case N_MUL: case N_VECTOR: case N_MATRIX:
            for (int i = 0; i < n->list.n; i++)
                node_detach_tree(n->list.args[i]);
            break;
        case N_POW:
            node_detach_tree(n->pow.base);
            node_detach_tree(n->pow.exp);
            break;
        case N_EQ:
            node_detach_tree(n->eq.lhs);
            node_detach_tree(n->eq.rhs);
            break;
        case N_CALL:
            for (int i = 0; i < n->call.n; i++)
                node_detach_tree(n->call.args[i]);
            break;
        case N_FUNC_DEF: node_detach_tree(n->funcdef.body); break;
        default: break;
    }
}

/* ===== 统一登记表 ===== */

typedef enum { CU_RAT, CU_MPFR, CU_RAW } CUKind;
typedef struct CUEntry {
    CUKind kind;
    void *ptr;
    int active;
    int seq;
    struct CUEntry *next;
} CUEntry;

static CUEntry *g_cu = NULL;
static int g_seq = 0;
static int g_protect = 0;   /* 嵌套 setjmp 的水位：只清 seq 更大的项 */

int cleanup_mark(void) { return g_seq; }
void cleanup_set_protect(int mark) { g_protect = mark; }

static void cu_add(CUKind kind, void *ptr) {
    CUEntry *e = malloc(sizeof(CUEntry));
    if (!e) error_throw("错误：内存不足");
    e->kind = kind;
    e->ptr = ptr;
    e->active = 1;
    e->seq = ++g_seq;
    e->next = g_cu;
    g_cu = e;
}

static CUEntry *cu_find_raw(void *p) {
    if (!p) return NULL;
    for (CUEntry *e = g_cu; e; e = e->next)
        if (e->active && e->kind == CU_RAW && e->ptr == p) return e;
    return NULL;
}

/* 同一个 mpq_t 地址理论上只登记一次，但数组 realloc 后 relocate 可能
 * 让多个登记项指向同一地址；全部摘除，避免 cleanup_round 重复 clear。 */
static void cu_remove(void *ptr) {
    for (CUEntry *e = g_cu; e; e = e->next)
        if (e->active && e->ptr == ptr) e->active = 0;
}

/* ---- 临时有理数 ---- */

void cleanup_rat_init(Rational r) {
    mpq_init(r);
    cu_add(CU_RAT, r);
}

void cleanup_rat_clear(Rational r) {
    cu_remove(r);
    mpq_clear(r);
}

void cleanup_rat_relocate(mpq_ptr old, mpq_ptr newp) {
    if (old == newp) return;
    for (CUEntry *e = g_cu; e; e = e->next)
        if (e->active && e->kind == CU_RAT && e->ptr == (void *)old)
            e->ptr = (void *)newp;
}

void cleanup_rat_move(mpq_ptr from, mpq_ptr to) {
    if (from == to) return;
    for (CUEntry *e = g_cu; e; e = e->next)
        if (e->active && e->kind == CU_RAT && e->ptr == (void *)from)
            e->ptr = (void *)to;
}

/* ---- 临时 MPFR ---- */

void cleanup_mpfr_init(mpfr_ptr x, mpfr_prec_t prec) {
    mpfr_init2(x, prec);
    cu_add(CU_MPFR, x);
}

void cleanup_mpfr_clear(mpfr_ptr x) {
    cu_remove(x);
    mpfr_clear(x);
}

/* ---- 原始内存 ---- */

void *cleanup_alloc(size_t n) {
    void *p = malloc(n ? n : 1);
    if (!p) error_throw("错误：内存不足");
    cu_add(CU_RAW, p);
    return p;
}

void *cleanup_calloc(size_t n, size_t sz) {
    void *p = calloc(n ? n : 1, sz ? sz : 1);
    if (!p) error_throw("错误：内存不足");
    cu_add(CU_RAW, p);
    return p;
}

char *cleanup_strdup(const char *s) {
    size_t n = strlen(s) + 1;
    char *p = malloc(n);
    if (!p) error_throw("错误：内存不足");
    memcpy(p, s, n);
    cu_add(CU_RAW, p);
    return p;
}

void cleanup_free(void *p) {
    if (!p) return;
    CUEntry *e = cu_find_raw(p);
    if (e) e->active = 0;
    free(p);
}

void cleanup_detach_ptr(void *p) {
    CUEntry *e = cu_find_raw(p);
    if (e) e->active = 0;
}

void *xrealloc(void *p, size_t n) {
    if (n == 0) n = 1;   /* realloc(p,0) 的返回值由实现定义，统一成可 free 的块 */
    void *t = realloc(p, n);
    if (!t) error_throw("错误：内存不足");
    if (p) {
        CUEntry *e = cu_find_raw(p);
        if (e) e->ptr = t;
    } else {
        cu_add(CU_RAW, t);   /* xrealloc(NULL, n) 也纳入兜底 */
    }
    return t;
}

/* ===== 清理 ===== */

/* 抛错瞬间：栈帧全部还活着，立刻释放登记的临时数值。
 * 必须在 error_throw 的 longjmp 之前调用。
 * 只处理 RAT/MPFR；CU_RAW 是堆指针，留在表里由 cleanup_round 兜底。 */
void cleanup_numeric_now(void) {
    for (CUEntry *e = g_cu; e; e = e->next) {
        if (!e->active || e->seq <= g_protect) continue;
        if (e->kind == CU_RAT) { mpq_clear((mpq_ptr)e->ptr); e->active = 0; }
        else if (e->kind == CU_MPFR) { mpfr_clear((mpfr_ptr)e->ptr); e->active = 0; }
    }
}

void cleanup_round(void) {
    Node *cur = g_nodes;
    g_nodes = NULL;
    while (cur) {
        Node *next = cur->reg_next;
        cur->reg_active = 0;
        cur->reg_prev = cur->reg_next = NULL;
        node_dispose_shallow(cur);
        cur = next;
    }

    CUEntry *e = g_cu;
    g_cu = NULL;
    g_seq = 0;
    g_protect = 0;
    while (e) {
        CUEntry *next = e->next;
        if (e->active) {
            if (e->kind == CU_RAT) mpq_clear((mpq_ptr)e->ptr);
            else if (e->kind == CU_MPFR) mpfr_clear((mpfr_ptr)e->ptr);
            else free(e->ptr);
        }
        free(e);
        e = next;
    }
}
