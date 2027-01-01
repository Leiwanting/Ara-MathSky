/* order.h - 表达式排序 */
#ifndef ORDER_H
#define ORDER_H

#include "node.h"

/* 比较两个节点，返回 <0、0、>0 */
int node_compare(Node *a, Node *b);

#endif