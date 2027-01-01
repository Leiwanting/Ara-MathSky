/* SPDX-License-Identifier: AGPL-3.0-only */
/* Copyright (c) 2026 Laevatain */
/* cleanup.h - 一轮计算的统一回收
 *
 * 错误用 longjmp 恢复，栈上局部指针会失效。为此所有节点、临时 GMP/MPFR
 * 数值以及原始内存块都在「分配时登记、显式释放时摘除」，一轮结束（正常
 * 或报错）后由 cleanup_round() 兜底回收。Env / FuncTable 持久持有的树用
 * node_detach_tree() 脱离登记。
 */
#ifndef CLEANUP_H
#define CLEANUP_H

#include <stddef.h>
#include <mpfr.h>
#include "node.h"
#include "error.h"

/* 节点：由 node.c 调用 */
Node *node_alloc_raw(void);
void node_unregister(Node *n);
void node_detach_tree(Node *n);
void node_dispose_shallow(Node *n);   /* 只释放自身资源，不递归 */

/* 临时 mpq_t（rat_init/rat_clear 走这里） */
void cleanup_rat_init(Rational r);
void cleanup_rat_clear(Rational r);
/* 含 mpq_t 的数组被 realloc 搬走时，把登记项改指向新地址 */
void cleanup_rat_relocate(mpq_ptr old, mpq_ptr newp);
/* 结构体被浅拷贝到另一个槽位时，把登记项一并搬到新地址 */
void cleanup_rat_move(mpq_ptr from, mpq_ptr to);

/* 临时 mpfr_t */
void cleanup_mpfr_init(mpfr_ptr x, mpfr_prec_t prec);
void cleanup_mpfr_clear(mpfr_ptr x);
#define MPFR_INIT2(x, p) cleanup_mpfr_init((x), (p))
#define MPFR_CLEAR(x)    cleanup_mpfr_clear((x))

/* 原始内存：登记过的指针由 cleanup_round 兜底释放。
 * 未登记的指针交给 cleanup_free 时就是一次普通 free，可安全替换所有 free()。 */
void *cleanup_alloc(size_t n);
void *cleanup_calloc(size_t n, size_t sz);
char *cleanup_strdup(const char *s);
void cleanup_free(void *p);
/* 节点被 Env / FuncTable 持久持有时，把它内部的数组/字符串一并脱离登记 */
void cleanup_detach_ptr(void *p);

/* 嵌套 setjmp（试探性求解）保护：只清理水位之后登记的数值项，
 * 避免误清外层栈帧里仍活着的 mpq_t / mpfr_t。 */
int cleanup_mark(void);
void cleanup_set_protect(int mark);

/* 抛错的瞬间（longjmp 之前、栈帧仍有效）立即释放登记的临时数值 */
void cleanup_numeric_now(void);

/* 一轮结束：回收仍登记的节点、数值与原始内存 */
void cleanup_round(void);

/* 带检查的 realloc：失败抛错，绝不返回 NULL；自动改写登记项 */
void *xrealloc(void *p, size_t n);

#endif
