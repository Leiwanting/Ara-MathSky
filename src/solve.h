/* solve.h - 方程求解 */
#ifndef SOLVE_H
#define SOLVE_H

#include "node.h"

Node *solve(Node *eq, const char *var);
Node *solve_system(Node *eqs, Node *vars);

/* 方阵的特征值，返回 N_VECTOR（元素是 N_EQ(lambda, 值)） */
Node *eigenvalues(Node *A);

#endif