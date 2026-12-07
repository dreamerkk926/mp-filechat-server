#include "create_thread_group.h"

#include <stdio.h>
#include <stdlib.h>
#include <errno.h>

int create_thread_group(int thread_num, worker_func_t worker_func) {
    if (thread_num <= 0 || worker_func == NULL) {
        fprintf(stderr, "Invalid arguments for thread group.\n");
        return -1;
    }

    for (int i = 0; i < thread_num; i++) {
        pthread_t tid;
        int ret = pthread_create(&tid, NULL, worker_func, NULL);
        
        if (ret != 0) {
            errno = ret;
            perror("pthread_create failed");
            return -1; // 可以根据实际情况决定是否回收已创建的线程
        }
        
        // 将线程设置为分离状态，线程结束时自动回收资源，避免僵尸线程
        pthread_detach(tid); 
    }
    
    printf("Successfully created %d worker threads.\n", thread_num);
    return 0;
}