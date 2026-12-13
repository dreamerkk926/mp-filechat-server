#include "chatroom.h"
#include <string.h>
#include <stdio.h>
#include <unistd.h>

struct User users[USER_CNT];
pthread_mutex_t users_mutex = PTHREAD_MUTEX_INITIALIZER;

void init_users() {
    for (int i = 0; i < USER_CNT; i++) {
        users[i].fd = -1;
        users[i].is_online = 0;
        memset(users[i].name, 0, sizeof(users[i].name));
        strcpy(users[i].name, "匿名");
        users[i].last_active = 0;
    }
}

void get_json_value(const char *json, const char *key, char *out_val, int max_len) {
    char search_key[64];
    sprintf(search_key, "\"%s\":\"", key);
    const char *start = strstr(json, search_key);
    if (start) {
        start += strlen(search_key);
        const char *end = strchr(start, '"');
        if (end) {
            int len = end - start;
            if (len > 0 && len < max_len) {
                strncpy(out_val, start, len);
                out_val[len] = '\0';
                return;
            }
        }
    }
    out_val[0] = '\0';
}

void broadcast(int sender_fd, const char *sender_name, const char *msg) {
    char out_buf[MAX_MSG_LEN + MAX_NAME_LEN + 32];
    snprintf(out_buf, sizeof(out_buf), "[%s]: %s\n", sender_name, msg);
    
    pthread_mutex_lock(&users_mutex);
    for (int i = 0; i < USER_CNT; i++) {
        if (users[i].is_online && users[i].fd != sender_fd) {
            write(users[i].fd, out_buf, strlen(out_buf));
        }
    }
    pthread_mutex_unlock(&users_mutex);
}

void handle_command(int c_fd, const char *json_str) {
    int slot = c_fd % USER_CNT;
    char value[MAX_MSG_LEN];

    // 1. 处理 {"name":"xxx"}
    get_json_value(json_str, "name", value, MAX_NAME_LEN);
    if (strlen(value) > 0) {
        pthread_mutex_lock(&users_mutex);
        users[slot].fd = c_fd;
        users[slot].is_online = 1;
        strncpy(users[slot].name, value, MAX_NAME_LEN - 1);
        users[slot].name[MAX_NAME_LEN - 1] = '\0'; // 【坑6】strncpy 不保证 \0 结尾
        pthread_mutex_unlock(&users_mutex);

        char sys_msg[MAX_NAME_LEN + 32];
        snprintf(sys_msg, sizeof(sys_msg), "%s 上线了", value);
        broadcast(c_fd, "系统", sys_msg);
        return;
    }

    // 2. 处理 {"msg":"xxx"}
    get_json_value(json_str, "msg", value, MAX_MSG_LEN);
    if (strlen(value) > 0) {
        char sender_name[MAX_NAME_LEN] = "未知";
        pthread_mutex_lock(&users_mutex);
        if (users[slot].is_online && users[slot].fd == c_fd) {
            strncpy(sender_name, users[slot].name, MAX_NAME_LEN - 1);
            sender_name[MAX_NAME_LEN - 1] = '\0';
        }
        pthread_mutex_unlock(&users_mutex);

        broadcast(c_fd, sender_name, value);
        return;
    }

    printf("[Warn] Invalid JSON from fd %d: %s\n", c_fd, json_str);
}