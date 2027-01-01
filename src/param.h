/* param.h - 参数方程求导 */
#ifndef PARAM_H
#define PARAM_H

#include "node.h"

/* 参数方程 x = x(t), y = y(t)，求 dy/dx = (dy/dt) / (dx/dt) */
Node *diff_param(Node *xexpr, Node *yexpr, const char *tvar);

#endif