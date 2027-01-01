/* expand.h - 多项式展开 */
#ifndef EXPAND_H
#define EXPAND_H

#include "node.h"

/* 展开表达式：应用分配律、幂次展开 */
Node *expand(Node *n);

#endif