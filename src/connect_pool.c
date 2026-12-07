#include "connect_pool.h"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/mman.h>
#include <string.h>

#define CONNECT_POOL_SIZE 1024 //连接池大小

/*连接池节点*/
struct connect_node{
    int connect_fd;
    char buffer[4096];
};



/*连接池*/
struct connect_pool{
    struct connect_node nodes[CONNECT_POOL_SIZE];  //连接点数组
    unsigned int head; //指向队头
    unsigned int tail; //指向队尾

    pthread_mutex_t mutex; // 进程间互斥锁

    pthread_cond_t not_empty; // 进程间条件变量（用于唤醒消费者）
    pthread_cond_t not_full;  // 进程间条件变量（用于唤醒生产者）


};

struct connect_pool* pool = NULL; //我们的连接池指针

/*连接池初始化*/
void connect_pool_init(){
    printf("connect_pool_init start!\n");
    pool = mmap(NULL, sizeof(struct connect_pool), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);

    if (pool == MAP_FAILED) {
        perror("mmap failed");
        exit(1);
    }
    pool->head = pool->tail = 0;

    /*初始化进程间锁的属性*/
    pthread_mutexattr_t mutex_attr;
    pthread_mutexattr_init(&mutex_attr);
    pthread_mutexattr_setpshared(&mutex_attr, PTHREAD_PROCESS_SHARED);
    pthread_mutex_init(&pool->mutex, &mutex_attr);
    pthread_mutexattr_destroy(&mutex_attr);

    /*初始化进程间条件变量属性*/
    pthread_condattr_t cond_attr;
    pthread_condattr_init(&cond_attr);
    pthread_condattr_setpshared(&cond_attr, PTHREAD_PROCESS_SHARED);
    pthread_cond_init(&pool->not_empty, &cond_attr);
    pthread_cond_init(&pool->not_full, &cond_attr);
    pthread_condattr_destroy(&cond_attr);

    printf("connect_pool_init done!\n");

}

/*把连接压入连接池*/
void push_node(int fd){
    pthread_mutex_lock(&pool->mutex); //保证获取锁

    /*这里是当连接池满了，需要唤醒消费者去取连接*/
    while((pool->tail + 1) % CONNECT_POOL_SIZE == pool->head){
        pthread_cond_wait(&pool->not_full, &pool->mutex);
    }

    pool->nodes[pool->tail].connect_fd = fd;
    pool->tail = (pool->tail + 1) % CONNECT_POOL_SIZE;
    
    // 唤醒等待的消费者进程
    pthread_cond_signal(&pool->not_empty);
    pthread_mutex_unlock(&pool->mutex);
}

/*从连接池中获取连接*/
int pop_node(){
    pthread_mutex_lock(&pool->mutex); //保证获取锁

    while(pool->head == pool->tail){
        pthread_cond_wait(&pool->not_empty, &pool->mutex);
    }

    int ret = pool->nodes[pool->head].connect_fd;
    pool->head = (pool->head + 1) % CONNECT_POOL_SIZE;

    // 唤醒可能在等待的生产者
    pthread_cond_signal(&pool->not_full);
    pthread_mutex_unlock(&pool->mutex);

    return ret;
}