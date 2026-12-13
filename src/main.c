#include "listen_socket.h" //套接字创建模块
#include "create_thread_group.h" //创建线程组模块
#include "connect_pool.h" //连接池模块
#include <sys/epoll.h> //添加epoll
#include <errno.h> // 需要 errno
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdint.h> // 为了使用 uint32_t
#include <fcntl.h> 
#include "chatroom.h" //聊天室模块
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


void *worker_thread(void *arg) {
    while (1) {
        // 1. 从连接池拿任务（没任务就阻塞睡眠）
        int c_fd = pop_node();
        
        char buf[BUFFER_SIZE];
        memset(buf, 0, sizeof(buf));
        
        // 2. 读取数据
        int n = read(c_fd, buf, sizeof(buf) - 1);
        
        if (n > 0) {
            // ================= 读取成功，处理业务 =================
            buf[n] = '\0';
            
            // 【核心】按 '\n' 分割消息处理 TCP 黏包
            // 必须用 strtok_r，因为 strtok 是非线程安全的，多线程下用会导致数据错乱！
            char *saveptr = NULL;
            char *line = strtok_r(buf, "\n", &saveptr);
            
            while (line != NULL) {
                // 跳过空行（客户端可能多敲了回车）
                if (strlen(line) > 0) {
                    handle_command(c_fd, line); // 调用你的 chatroom.c 里的业务函数
                }
                line = strtok_r(NULL, "\n", &saveptr);
            }
            
            // 处理完毕，重新把 fd 注册进 epoll，等待下一次数据（配合 EPOLLONESHOT）
            register_epoll_event(epfd, c_fd, EPOLLIN | EPOLLONESHOT);
            
        } else if (n == 0) {
            // ================= 客户端正常断开 (n == 0) =================
            printf("[Worker] Client fd %d disconnected normally.\n", c_fd);
            
            int slot = c_fd % USER_CNT;
            char offline_msg[MAX_NAME_LEN + 64];
            int need_broadcast = 0;
            
            pthread_mutex_lock(&users_mutex);
            if (users[slot].fd == c_fd) {
                // 清理槽位
                users[slot].is_online = 0;
                users[slot].fd = -1;
                snprintf(offline_msg, sizeof(offline_msg), "%s 下线了", users[slot].name);
                need_broadcast = 1;
            }
            pthread_mutex_unlock(&users_mutex); // 【极度关键】必须先解锁，再广播！
            
            // 广播下线通知（broadcast 内部也会加锁，所以上面必须先 unlock，否则死锁）
            if (need_broadcast) {
                broadcast(c_fd, "系统", offline_msg);
            }
            
            // 彻底清理 epoll 和 fd
            epoll_ctl(epfd, EPOLL_CTL_DEL, c_fd, NULL);
            close(c_fd);
            
        } else {
            // ================= 读取错误 (n < 0) =================
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                // 非阻塞模式下，如果没数据了会返回这个。
                // 重新注册 epoll，等下一次通知
                register_epoll_event(epfd, c_fd, EPOLLIN | EPOLLONESHOT);
            } else if (errno == EINTR) {
                // 被系统信号打断，重新注册等下次
                register_epoll_event(epfd, c_fd, EPOLLIN | EPOLLONESHOT);
            } else {
                // 真正的读取错误（比如客户端拔网线、连接被重置）
                perror("[Worker] read error");
                
                int slot = c_fd % USER_CNT;
                char offline_msg[MAX_NAME_LEN + 64];
                int need_broadcast = 0;
                
                pthread_mutex_lock(&users_mutex);
                if (users[slot].fd == c_fd) {
                    users[slot].is_online = 0;
                    users[slot].fd = -1;
                    snprintf(offline_msg, sizeof(offline_msg), "%s 异常断线了", users[slot].name);
                    need_broadcast = 1;
                }
                pthread_mutex_unlock(&users_mutex);
                
                if (need_broadcast) {
                    broadcast(c_fd, "系统", offline_msg);
                }
                
                epoll_ctl(epfd, EPOLL_CTL_DEL, c_fd, NULL);
                close(c_fd);
            }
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
    init_users();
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