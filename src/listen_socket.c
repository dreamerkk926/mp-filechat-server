#include "listen_socket.h"

int create_default_socket(int port) {
    int lfd = socket(AF_INET, SOCK_STREAM, 0);
    if (lfd < 0) { 
        perror("socket"); 
        return -1; 
    }

    int opt = 1;
    setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    addr.sin_port        = htons(port);        // 端口要转网络字节序
    addr.sin_addr.s_addr = htonl(INADDR_ANY);  // 监听所有网卡

    if (bind(lfd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
        perror("bind"); 
        close(lfd); // 发生错误了，记得把刚刚创建的 fd 关掉，防止资源泄漏
        return -1;
    }

    if (listen(lfd, 128) < 0) {
        perror("listen"); 
        close(lfd);
        return -1;
    }
    
    printf("Server listening on port 8080...\n");
    return lfd;
}