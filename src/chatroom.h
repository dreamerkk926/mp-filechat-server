#ifndef _CHATROOM_H_      
#define _CHATROOM_H_

#include <pthread.h>
#include <time.h>            // 【坑2】用了 time_t 必须包含

#define USER_CNT 1024
#define MAX_NAME_LEN 32
#define MAX_MSG_LEN 1024

// 【坑3】你的源文件用的是 User，头文件定义的是 struct User，必须 typedef 才能对齐
struct User{
    int fd;
    int is_online;
    char name[MAX_NAME_LEN];   // 【坑4】源文件里用 users[i].name，头文件里却写 nickname
    time_t last_active;
};

extern struct User users[USER_CNT];
extern pthread_mutex_t users_mutex;

void init_users();
void get_json_value(const char *json, const char *key, char *out_val, int max_len);
void broadcast(int sender_fd, const char *sender_name, const char *msg);
void handle_command(int c_fd, const char *json_str);

#endif