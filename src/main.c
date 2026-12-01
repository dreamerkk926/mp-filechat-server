#include "connect_pool.h"
#include "listen_socket.h" // 如果你封装了socket，可以在这里引入，我下面为了直观直接写了
#include <string.h>
#include <unistd.h>
#include <sys/types.h> 
#include <stdio.h>
#include <stdlib.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/wait.h>

#define WORKER_NUM 4

int main(){
    // 1. 创建监听套接字
    int lfd = socket(AF_INET, SOCK_STREAM, 0);
    if (lfd < 0) { perror("socket"); return 1; }

    int opt = 1;
    setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_port        = htons(8080);
    addr.sin_addr.s_addr = htonl(INADDR_ANY);

    if (bind(lfd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        perror("bind"); return 1;
    }

    if (listen(lfd, 128) < 0) {
        perror("listen"); return 1;
    }
    printf("Server listening on port 8080...\n");

    // 2. 初始化共享内存连接池（必须在 fork 之前！）
    connect_pool_init();

    // 3. 创建进程池 (Prefork)
    for(int i = 0; i < WORKER_NUM; ++i){
        pid_t pid = fork(); 
        if(pid == 0){
            // ============ 子进程逻辑 ============
            while(1){
                // 从连接池拿连接（内部有进程间锁保护）
                int c_fd = pop_node(); 
                
                // Echo 业务逻辑：读什么回什么
                char buf[1024];
                memset(buf, 0, sizeof(buf));
                int n = read(c_fd, buf, sizeof(buf) - 1);
                if (n > 0) {
                    // printf("[Worker %d] Received: %s", getpid(), buf);
                    write(c_fd, buf, n); // 回声
                } else if (n < 0) {
                    perror("read");
                }
                
                close(c_fd); // 处理完毕，关闭客户端连接
            }
            exit(0); // 子进程永不走到这里，除非发生异常
        }
    }

    // ============ 主进程逻辑 (生产者) ============
    // 忽略 SIGCHLD 信号，防止子进程意外退出变成僵尸进程
    signal(SIGCHLD, SIG_IGN); 

    while (1) {
        int conn_fd = accept(lfd, NULL, NULL);
        if (conn_fd > 0) {
            // 将新连接丢进共享内存池
            push_node(conn_fd); 
        } else {
            perror("accept");
        }
    }

    return 0;
}