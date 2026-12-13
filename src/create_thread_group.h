#ifndef CREATE_THREAD_GROUP_H
#define CREATE_THREAD_GROUP_H

#include <pthread.h>

// 定义工作线程的函数指针类型
typedef void *(*worker_func_t)(void *arg);

/**
 * 创建一个线程组（线程池）
 * @param thread_num  要创建的线程数量
 * @param worker_func 工作线程执行的业务逻辑函数
 * @return 成功返回 0，失败返回 -1
 */
int create_thread_group(int thread_num, worker_func_t worker_func);

#endif