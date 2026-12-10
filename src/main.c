#include "listen_socket.h"
#include "create_thread_group.h"
#include "connect_pool.h"
#include <sys/epoll.h>
#include <errno.h> // 需要 errno
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdint.h> // 为了使用 uint32_t
#include <fcntl.h> 
#define THREAD_NUM 8
#define BUFFER_SIZE 1024

int epfd; 




/**
 * 注册或修改 epoll 事件
 * @param epfd    epoll 实例描述符
 * @param fd      要注册/修改的文件描述符
 * @param events  事件类型（如 EPOLLIN, EPOLLIN | EPOLLONESHOT 等）
 */
void register_epoll_event(int epfd, int fd, uint32_t events) {
    struct epoll_event ev;
    ev.events = events;
    ev.data.fd = fd;

    // 先尝试添加
    if (epoll_ctl(epfd, EPOLL_CTL_ADD, fd, &ev) < 0) {
        // 如果已经存在，说明是重新激活，改为修改操作
        if (errno == EEXIST) {
            if (epoll_ctl(epfd, EPOLL_CTL_MOD, fd, &ev) < 0) {
                perror("epoll_ctl MOD failed");
            }
        } else {
            perror("epoll_ctl ADD failed");
        }
    }
}


/* 线程函数处理业务（Echo测试）*/
void *worker_thread(void *arg) {
    while (1) {
        int c_fd = pop_node(); // 阻塞获取任务
        
        char buf[BUFFER_SIZE];
        memset(buf, 0, sizeof(buf));
        
        int n = read(c_fd, buf, sizeof(buf) - 1);
        if (n > 0) {
            // 简单 Echo：读到什么写什么
            write(c_fd, buf, n);
            register_epoll_event(epfd, c_fd, EPOLLIN | EPOLLONESHOT); 

        } else {
            // n == 0 (正常断开) 或 n < 0 (异常)
            if (n < 0) perror("read error");
            printf("Client disconnected: fd=%d\n", c_fd);
            
            // 从 epoll 移除
            epoll_ctl(epfd, EPOLL_CTL_DEL, c_fd, NULL);
            close(c_fd);
        }
    }
    return NULL;
}

int main() {
    int lfd = create_default_socket(8080);
    if (lfd < 0) return -1;
    
    int flags = fcntl(lfd, F_GETFL, 0);
    fcntl(lfd, F_SETFL, flags | O_NONBLOCK);
    
    connect_pool_init();
    
    epfd = epoll_create(1);
    if (epfd < 0) { perror("epoll_create"); return -1; }

    register_epoll_event(epfd, lfd, EPOLLIN); // 把 lfd 注册进 epoll


    if (create_thread_group(THREAD_NUM, worker_thread) != 0) {
        fprintf(stderr, "Failed to create thread group.\n");
        return -1;
    }

    struct epoll_event events[1024];
    
    while(1){
        int nfds = epoll_wait(epfd, events, 1024, -1);
        if (nfds < 0) {
            perror("epoll_wait");
            continue;
        }

        for (int i = 0; i < nfds; i++) {
            int current_fd = events[i].data.fd;
            
            if (current_fd == lfd) {
                while (1) {
                    int c_fd = accept(lfd, NULL, NULL);
                    if (c_fd < 0) {
                        // 如果没连接了，正常退出
                        if (errno == EAGAIN || errno == EWOULDBLOCK) {
                            break;
                        }
                        // 如果被信号打断了，重试
                        if (errno == EINTR) {
                            continue;
                        }
                        // 其他错误
                        perror("accept error");
                        break;
                    }
                    printf("New client: fd=%d\n", c_fd);
                    // 【强烈建议】把客户端套接字也设为非阻塞，防止后面 read/write 卡死线程
                    int c_flags = fcntl(c_fd, F_GETFL, 0);
                    fcntl(c_fd, F_SETFL, c_flags | O_NONBLOCK);
                    register_epoll_event(epfd, c_fd, EPOLLIN | EPOLLONESHOT);
                }
            } else {
                // 把有数据的 fd 丢给工作线程
                push_node(current_fd);
            }
        }
    }
    return 0;
}