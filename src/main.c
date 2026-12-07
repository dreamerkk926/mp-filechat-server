#include "listen_socket.h"
#include "create_thread_group.h"
#include "connect_pool.h"
#include <sys/epoll.h>
// ... 其他头文件 ...

#define THREAD_NUM 8
int epfd; 
// 你的业务线程函数（留在 main.c，因为它依赖你的业务全局变量）
void *worker_thread(void *arg) {
    while (1) {
        int c_fd = pop_node(); // 从全局连接池拿任务
        
    }
    return NULL;
}

int main() {
    //8080创建服务器套接字
    int lfd = create_default_socket(8080);
    if (lfd < 0) return -1;
    
    //连接池初始化
    connect_pool_init();


    /*线程池创建*/
    if (create_thread_group(THREAD_NUM, worker_thread) != 0) {
        fprintf(stderr, "Failed to create thread group.\n");
        return -1;
    }

    // 主线程进入 epoll 循环...
    // while (1) { ... }

    return 0;
}