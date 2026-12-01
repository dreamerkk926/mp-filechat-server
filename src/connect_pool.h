#ifndef _CONNECT_POOL_H_
#define _CONNECT_POOL_H_

void connect_pool_init();

void push_node(int fd);

int pop_node();

#endif