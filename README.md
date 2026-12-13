# mp-filechat-server

> 一个用纯 C + POSIX 接口实现的高并发聊天服务器：**epoll 事件驱动 + 固定线程池 + 环形连接队列**。

| 项目信息 | 值 |
| --- | --- |
| 语言 / 标准 | C（C99 及以上） |
| 运行平台 | Linux / UNIX（依赖 `epoll`、`mmap`、`pthread`，Windows 需在 WSL 下运行） |
| 核心机制 | `epoll` + `EPOLLONESHOT`、线程池、连接池、互斥锁、条件变量 |
| 监听端口 | `8080` |
| 构建方式 | `make`（产物 `build/server`） |
| 代码规模 | C 代码 5 个模块共 452 行 + 1 个 Python 测试脚本 75 行 |
| 当前版本 | v0.3 —— 文本聊天室完整可用；文件共享 / 多进程 / 心跳等仍在路线图中 |

---

## 目录

- [1. 项目简介](#1-项目简介)
- [2. 特性一览](#2-特性一览)
- [3. 目录结构](#3-目录结构)
- [4. 总体架构](#4-总体架构)
- [5. 一次请求的完整生命周期](#5-一次请求的完整生命周期)
- [6. 核心模块说明](#6-核心模块说明)
- [7. 通信协议](#7-通信协议)
- [8. 编译与运行](#8-编译与运行)
- [9. 测试与验证](#9-测试与验证)
- [10. 关键实现与踩坑记录](#10-关键实现与踩坑记录)
- [11. 功能点实施情况](#11-功能点实施情况)
- [12. 已知问题](#12-已知问题)
- [13. 后续路线图](#13-后续路线图)
- [14. 环境要求](#14-环境要求)

---

## 1. 项目简介

`mp-filechat-server` 的目标是**把操作系统课程里分散的知识点串成一个能真正跑起来的系统**：
多线程、线程池、互斥锁、条件变量、同步/异步网络编程、连接管理、I/O 多路复用，
以及后续的零拷贝、多进程模型。

服务器对外提供两类能力（分阶段落地）：

1. **客户端间通讯（已实现）**：多客户端同时在线，注册昵称后可以群聊，上下线会广播通知。
2. **文件共享（规划中）**：基于 `sendfile` 的零拷贝文件下发，见[第 13 节](#13-后续路线图)。

整个服务端不依赖任何第三方库，只用 glibc + pthread，可作为理解
「Reactor + Worker Pool」模型的最小可读实现。

---

## 2. 特性一览

| 能力 | 状态 | 说明 |
| --- | --- | --- |
| 单进程 8 线程并发处理 | ✅ | 线程池 `create_thread_group(8, worker_thread)` |
| epoll 事件驱动（异步 I/O） | ✅ | 主线程 `epoll_wait` + `EPOLLONESHOT`，无惊群 |
| 连接池（任务队列） | ✅ | 1024 容量环形队列，锁 + 条件变量同步 |
| 群聊 / 上下线广播 | ✅ | 用户表 + `broadcast()` 全量推送 |
| 线程安全设计 | ✅ | `pthread_mutex_t` 保护共享态，`strtok_r` 替代 `strtok` |
| 文件传输（零拷贝） | ❌ | 规划：`sendfile()` |
| 多进程 / prefork 进程池 | ❌ | 连接池已用进程共享属性，缺 `fork` |
| 客户端图形界面 | ❌ | 目前仅为脚本客户端 |
| 心跳 / 超时剔除 | ❌ | `last_active` 字段已预留但未使用 |

---

## 3. 目录结构

```
mp-filechat-server/
├── src/
│   ├── main.c                 205 行  epoll 事件循环 / accept / worker 业务
│   ├── listen_socket.c         33 行  socket → setsockopt → bind → listen
│   ├── listen_socket.h
│   ├── connect_pool.c          98 行  环形连接池（互斥锁 + 条件变量 + 共享内存）
│   ├── connect_pool.h
│   ├── create_thread_group.c   29 行  批量创建线程并 detach
│   ├── create_thread_group.h
│   ├── chatroom.c              87 行  用户表 / JSON 字段提取 / 广播 / 指令分发
│   ├── chatroom.h
│   └── test_client.py          75 行  3 用户并发测试脚本
├── docs/                              项目文档
│   ├── 项目讲解.pptx                   16 页项目汇报（架构、并发模型、踩坑、评分对照）
│   ├── 功能点实施情况.xlsx              18 项评分点逐条对照 + 统计 + 改进路线
│   └── 功能点实施情况.xls               同上，BIFF8 旧版格式（兼容旧 Excel / WPS）
├── scripts/                           文档生成脚本（Python，可重新生成 docs/）
│   ├── projdata.py                     评分点数据（三份产物共用的唯一事实来源）
│   ├── build_pptx.py / build_xlsx.py   生成 PPT / Excel
│   └── build_xls.py / biff8.py         生成 .xls（自带极简 BIFF8 写出器）
├── build/                             编译产物（*.o、server）
├── makefile                           gcc -Wall -Wextra -g -pthread
└── README.md
```

> `docs/` 与 `scripts/` 只服务于文档，不参与服务端编译（`makefile` 只收集 `src/*.c`）。

---

## 4. 总体架构

```
┌──────────────┐        ┌─────────────────────────────┐
│  Client A/B/C │  TCP   │        main.c 主线程         │
│  (test_client │◄──────►│  ┌───────────────────────┐  │
│     .py)      │  8080  │  │ create_default_socket │  │   listen_socket.c
└──────────────┘        │  │  accept() 循环         │  │
                        │  └───────────┬───────────┘  │
                        │              │ 就绪 fd       │
                        │  ┌───────────▼───────────┐  │
                        │  │ epoll_wait() 事件轮询  │  │   EPOLLONESHOT
                        │  │ 只做 accept / 投递     │  │
                        │  └───────────┬───────────┘  │
                        └──────────────┼──────────────┘
                                       │ push_node(fd)
                        ┌──────────────▼──────────────┐
                        │      connect_pool 连接池     │   环形队列 1024
                        │  mutex + not_empty/not_full │   connect_pool.c
                        └──────────────┬──────────────┘
                                       │ pop_node()（空则阻塞休眠）
                        ┌──────────────▼──────────────┐
                        │   worker_thread × 8 线程池   │   create_thread_group.c
                        │  read → 分帧 → 业务 → 重新   │
                        │  注册 EPOLLONESHOT          │
                        └──────────────┬──────────────┘
                                       │ handle_command / broadcast
                        ┌──────────────▼──────────────┐
                        │   chatroom 用户表 1024 槽位  │   users_mutex
                        │   fd / is_online / name     │   chatroom.c
                        └─────────────────────────────┘
```

**分层职责**

| 层 | 模块 | 职责 |
| --- | --- | --- |
| 接入层 | `listen_socket` | 创建监听 fd、`SO_REUSEADDR`、`listen(128)` |
| 事件层 | `main.c` 主线程 | `epoll_create/ctl/wait`，只做 `accept` 与任务投递 |
| 调度层 | `connect_pool` + `create_thread_group` | 就绪 fd 排队、唤醒空闲 worker |
| 业务层 | `chatroom` | 昵称注册、消息广播、掉线清理 |
| 客户端 | `test_client.py` | 多线程并发压测与联调 |

**为什么主线程不处理业务？**
`accept` 之后立刻返回事件循环，业务全部交给 worker。这样即使某个客户端读得慢、
某个广播写阻塞，也只会拖住一个 worker，不会阻塞新连接接入——这是把「接入」和「处理」
解耦带来的隔离性。

**`EPOLLONESHOT` 的作用**
同一个 fd 被唤醒后会自动失活，直到 worker 处理完再显式重新注册。
这保证**同一时刻只有一个线程在操作同一个连接**，因此单连接的 `read/handle/broadcast`
不需要再加锁，也避免了「多个 worker 同时读同一个 socket，把一条 JSON 拆成两半」的经典错误。

**回压（back pressure）**
worker 处理完才会重新 `EPOLLONESHOT` 注册，未处理完的 fd 不会再次触发事件，
任务不会无限堆积——这是本设计天然自带的限流能力。

---

## 5. 一次请求的完整生命周期

以客户端发送 `{"msg":"hello"}\n` 为例：

| 步骤 | 位置 | 动作 |
| --- | --- | --- |
| 1 | 客户端 | `sendall(b'{"msg":"hello"}\n')` |
| 2 | 主线程 | `epoll_wait` 返回该 fd 的 `EPOLLIN` |
| 3 | 主线程 | `push_node(fd)` 入队（池满则在 `not_full` 上等待） |
| 4 | worker | `pop_node()` 取到 fd（池空时在 `not_empty` 上休眠） |
| 5 | worker | `read(c_fd, buf, 1024)` |
| 6 | worker | `strtok_r(buf, "\n")` 按行切分，解决 TCP 黏包 |
| 7 | worker | `handle_command()` → 查用户表拿到昵称 → `broadcast()` |
| 8 | worker | 重新注册 `EPOLLIN \| EPOLLONESHOT`，等待下一次数据 |

若 `read` 返回 0（对端关闭）或真正的错误：清理用户表槽位 → **先解锁** → 广播下线 →
`EPOLL_CTL_DEL` → `close(fd)`。

---

## 6. 核心模块说明

### 6.1 `listen_socket` —— 建立监听

`socket → setsockopt(SO_REUSEADDR) → bind(0.0.0.0:8080) → listen(128)`。
`SO_REUSEADDR` 让服务器重启时不必等待 `TIME_WAIT` 结束，避免 `bind: Address already in use`。

### 6.2 `connect_pool` —— 环形连接池（生产者-消费者）

```c
struct connect_pool {
    struct connect_node nodes[1024];  // connect_fd + 预留 buffer
    unsigned int head, tail;          // 环形队列下标
    pthread_mutex_t mutex;
    pthread_cond_t  not_empty, not_full;
};
```

- **入队**：`tail` 前进一格；`(tail+1)%SIZE == head` 判满，满了在 `not_full` 上等。
- **出队**：`head == tail` 判空，空了在 `not_empty` 上等；取出后 `signal(not_full)`。
- 所有等待都用 `while` 而不是 `if`，防止**虚假唤醒**导致越界。
- 用 `mmap(MAP_SHARED | MAP_ANONYMOUS)` 分配 + `PTHREAD_PROCESS_SHARED` 属性的锁，
  是为了让将来 `fork` 出的子进程能共享同一份队列——目前虽未 fork，但这套基础设施已经就位。

> 注意：这里的「连接池」语义是**就绪连接队列 / 任务队列**，不是数据库连接池。

### 6.3 `create_thread_group` —— 线程池骨架

批量 `pthread_create` 后立刻 `pthread_detach`，线程退出时自动回收资源，不需要 `join`，
也避免僵尸线程。线程数与业务函数通过参数注入，模块本身与业务解耦。

### 6.4 `chatroom` —— 用户表与广播

```c
struct User {
    int fd;
    int is_online;
    char name[MAX_NAME_LEN];   // 32 字节
    time_t last_active;        // 预留给心跳/超时
};
struct User users[1024];       // 槽位 = fd % 1024
```

- `get_json_value()`：用 `strstr` 找 `"key":"` 再找结尾 `"`，零依赖解析两个固定字段。
- `handle_command()`：先尝试解析 `name`（注册/改名），再尝试解析 `msg`（发言）。
- `broadcast()`：持 `users_mutex` 遍历在线表，跳过发送者，逐个 `write()`。

### 6.5 `main.c` —— Reactor 主循环

```c
while (1) {
    int nfds = epoll_wait(epfd, events, 1024, -1);
    for (i = 0; i < nfds; i++) {
        if (events[i].data.fd == lfd) {
            while ((c = accept(lfd, NULL, NULL)) >= 0) {   // 非阻塞 accept 尽量取完
                set_nonblock(c);
                register_epoll_event(epfd, c, EPOLLIN | EPOLLONESHOT);
            }
        } else {
            push_node(events[i].data.fd);                  // 交棒给线程池
        }
    }
}
```

`register_epoll_event()` 先 `ADD`，遇到 `EEXIST` 自动降级为 `MOD`，
使「首次注册」和「处理完重新武装」可以共用同一个函数。

---

## 7. 通信协议

**帧格式：一行一条 JSON 文本，以 `\n` 结束。** 消息内部不允许出现 `\n` 和 `"`。

| 方向 | 报文 | 含义 |
| --- | --- | --- |
| 客户端 → 服务端 | `{"name":"Alice"}\n` | 注册 / 修改昵称，同时置为在线 |
| 客户端 → 服务端 | `{"msg":"大家好"}\n` | 发送群聊消息 |
| 服务端 → 客户端 | `[系统]: Alice 上线了\n` | 上线广播（不含本人） |
| 服务端 → 客户端 | `[Alice]: 大家好\n` | 聊天消息广播（不含本人） |
| 服务端 → 客户端 | `[系统]: Alice 下线了\n` | 正常断开 |
| 服务端 → 客户端 | `[系统]: Alice 异常断线了\n` | `read` 出错 |

**约束与限制**

- 每条报文必须以 `\n` 结尾，否则会被当成半条消息留在缓冲区里（见[已知问题](#12-已知问题)）。
- 解析器是简易实现：`"key":"value"` 必须**紧邻**（冒号后不能有空格），值里不能有 `"`。
- 单次 `read` 上限 1024 字节，单条消息建议不超过 1000 字节。
- 在线用户上限 1024（`USER_CNT`），昵称上限 31 字节。

**自己动手测一条**

```bash
printf '{"name":"Tom"}\n{"msg":"hi"}\n' | nc 127.0.0.1 8080
```

---

## 8. 编译与运行

### 8.1 依赖

- Linux 或 WSL（**原生 Windows 无法编译**：`sys/epoll.h`、`mmap` 的 `MAP_ANONYMOUS` 都是 POSIX 专有）
- `gcc`、`make`、`pthread` 库

### 8.2 编译

```bash
git clone https://github.com/dreamerkk926/mp-filechat-server.git
cd mp-filechat-server
make            # 等价于 gcc -Wall -Wextra -g -pthread src/*.c -o build/server
```

`makefile` 用 `$(wildcard src/*.c)` 自动收集源文件，新增模块无需改构建脚本。

### 8.3 运行

```bash
./build/server
# 输出：connect_pool_init start! / connect_pool_init done!
#       Server listening on port 8080...
#       Successfully created 8 worker threads.
```

服务器前台运行，日志直接 `printf` 到终端；`Ctrl+C` 结束进程。

### 8.4 手工编译（不用 make）

```bash
gcc -Wall -Wextra -g -pthread src/*.c -o build/server
```

---

## 9. 测试与验证

`src/test_client.py` 用 3 个线程模拟 Alice / Bob / Charlie 依次上线并互发消息，
服务端按协议下发的帧序列如下（依据 `chatroom.c` 的逻辑推导）：

```text
Alice → {"name":"Alice"}
Bob   ← [系统]: Alice 上线了

Bob   → {"name":"Bob"}
Alice ← [系统]: Bob 上线了

Alice → {"msg":"大家好，我是Alice"}
Bob   ← [Alice]: 大家好，我是Alice

Charlie → {"name":"Charlie"}
Alice ← [系统]: Charlie 上线了
Bob   ← [系统]: Charlie 上线了

Alice ✕ close
Bob   ← [系统]: Alice 下线了
```

运行：

```bash
# 终端 1
./build/server
# 终端 2
python3 src/test_client.py
```

**验证要点**

1. 上线顺序与广播对象正确（发消息者自己收不到自己的消息）。
2. 三个客户端并发发言，消息不串号、不丢失。
3. 断开后其余在线用户收到 `下线了` 通知，槽位被正确释放。
4. 用 `ss -ltnp | grep 8080` 确认监听；用 `top -H -p $(pgrep server)` 可看到 9 个线程（1 主 + 8 worker）。

---

## 10. 关键实现与踩坑记录

| # | 坑 | 现象 | 解决 |
| --- | --- | --- | --- |
| 1 | **持锁广播 → 自锁死锁** | 服务卡死，CPU 0% | `users_mutex` 内只改状态、取昵称，`unlock` 之后再 `broadcast()`（`main.c:93-97`） |
| 2 | **TCP 黏包 / 拆包** | 两条消息粘成一条，或半条 JSON 解析失败 | 约定 `\n` 分帧；`strtok_r` 逐行处理 |
| 3 | **`strtok` 非线程安全** | 多线程下消息内容互相污染 | 换 `strtok_r`，每个线程用自己的 `saveptr` |
| 4 | **`strncpy` 不补 `\0`** | 昵称 32 字节时 `strlen` 越界读到脏数据 | 显式 `name[MAX_NAME_LEN-1] = '\0'`（`chatroom.c:62`） |
| 5 | **忘记重新注册 → 连接失联** | 客户端只发得进第一条消息 | 每个分支处理完都 `register_epoll_event(..., EPOLLIN\|EPOLLONESHOT)` |
| 6 | **`accept` 只取一个连接** | 高并发下连接积压、握手超时 | `while` 循环 `accept` 直到 `EAGAIN` |
| 7 | **端口复用** | 重启服务时报 `bind: Address already in use` | `setsockopt(SO_REUSEADDR)`（`listen_socket.c:11`） |

---

## 11. 功能点实施情况

> 完整版（含代码行号证据、统计汇总、改进路线）见 **`docs/功能点实施情况.xlsx`**（同时提供 `.xls`）。

| 序号 | 知识点类别 | 具体技术要求或特性 | 评分等级 | 实施状态 | 代码位置 |
| --- | --- | --- | --- | --- | --- |
| 1 | 基础要求 | UNIX 系统下可编译运行 | 及格 | ✅ 已实现 | `makefile:1-35`、`main.c:4` |
| 2 | 多线程 | 代码中包含多线程部分 | 中 | ✅ 已实现 | `main.c:159`、`create_thread_group.c:13-25` |
| 3 | 多进程 | 代码中包含多进程部分 | 中 | ⚠️ 部分实现 | `connect_pool.c:38-59`（共享内存已就绪，未 fork） |
| 4 | 网络编程 | 同步网络代码实现 | 中 | ✅ 已实现 | `listen_socket.c:3-33`、`main.c:55` |
| 5 | 网络编程 | 异步网络代码实现 | 中 | ✅ 已实现 | `main.c:148-203`（epoll + 非阻塞） |
| 6 | 连接管理 | 连接池功能实现 | 中 | ✅ 已实现 | `connect_pool.c:9-98` |
| 7 | 同步机制 | 使用锁（互斥锁、自旋锁等） | 中 | ✅ 已实现 | `connect_pool.c:25`、`chatroom.c:7` |
| 8 | 同步机制 | 使用条件变量 | 中 | ✅ 已实现 | `connect_pool.c:27-28,57-58,86-88` |
| 9 | 多线程优化 | 实现线程池 | 良 | ✅ 已实现 | `main.c:13,159`、`create_thread_group.c:7-29` |
| 10 | 多进程优化 | 实现进程池 | 良 | ❌ 未实现 | 无 `fork`，共享内存基础设施已具备 |
| 11 | 功能增强 | 图形界面（ncurses、Qt 等） | 良 | ❌ 未实现 | 无相关依赖 |
| 12 | 功能增强 | 延时代码（模拟延迟、心跳机制） | 良 | ❌ 未实现 | `chatroom.h:16` 的 `last_active` 未使用 |
| 13 | 连接池优化 | 考虑同步机制（线程安全设计） | 良 | ⚠️ 部分实现 | `main.c:64`（`strtok_r`）；槽位按 `fd%1024` 映射有碰撞风险 |
| 14 | 连接池优化 | 考虑互斥机制（避免竞态条件） | 良 | ⚠️ 部分实现 | `main.c:93-98`（先解锁再广播）；连接生命周期缺统一状态机 |
| 15 | 高级特性 | `sendfile` 零拷贝传输 | 优 | ❌ 未实现 | 无 `sendfile` 调用，无文件指令 |
| 16 | 高级特性 | `epoll` 高效 I/O 多路复用 | 优 | ✅ 已实现 | `main.c:16,27-43,153-203` |
| 17 | 高级特性 | `prefork` 模型（预派生子进程） | 优 | ❌ 未实现 | 无 `fork` / `SO_REUSEPORT` |
| 18 | 综合设计 | 多模块结合（线程池 + 聊天室 + 连接池） | 优 | ✅ 已实现 | `src/` 五模块 + `makefile` |

**统计**：已实现 **10** 项 ｜ 部分实现 **3** 项 ｜ 未实现 **5** 项 ｜ 覆盖率 **55.6%**（部分实现按 50% 计为 **61.1%**）。

| 评分等级 | 项数 | 已实现 | 部分实现 | 未实现 |
| --- | --- | --- | --- | --- |
| 及格 | 1 | 1 | 0 | 0 |
| 中 | 7 | 6 | 1 | 0 |
| 良 | 6 | 1 | 2 | 3 |
| 优 | 4 | 2 | 0 | 2 |

---

## 12. 已知问题

1. **半包未处理**：没有 per-connection 接收缓冲，若一次 `read` 只读到半条 JSON，
   剩余部分会在下一次 `read` 时被当作新消息，导致解析失败。正确做法是为每个连接维护
   行缓冲（`fd → buffer` 映射），凑满一行再解析。
2. **槽位映射碰撞**：`slot = fd % 1024` 在 fd 回绕或复用时会撞到同一个槽位，
   两人可能互相顶掉在线状态。应改为「空闲槽位查找 + fd→slot 映射表」。
3. **广播持锁写**：`broadcast()` 在 `users_mutex` 内对每个在线 fd 调 `write()`，
   一个慢客户端（或已关闭的 fd）会拖住整轮广播。应先拷贝 fd 列表，解锁后再逐个写。
4. **无心跳/超时**：客户端拔网线后只能等内核探测到 RST 才清理，期间槽位一直占用。
5. **文件共享未落地**：项目名中的 *filechat* 尚未实现，`sendfile` 只在路线图里。
6. **线程数硬编码**：`#define THREAD_NUM 8`，且没有优雅退出的停止标志。

---

## 13. 后续路线图

| 优先级 | 待办 | 关联评分点 | 现状 | 改造要点 |
| --- | --- | --- | --- | --- |
| P0 | **prefork 多进程模型** | 3 / 10 / 17 | 共享池已就绪 | `fork()` N 个子进程，共享监听 fd 与连接池，子进程各自建 epoll |
| P0 | **`sendfile` 文件下发** | 15 / 18 | 无 | 协议新增 `{"cmd":"pull","file":...}`，`open → fstat → sendfile` 循环 |
| P1 | 心跳与超时剔除 | 12 | 字段闲置 | `SO_KEEPALIVE` + 定时线程扫描 `last_active`，超时则踢出 |
| P1 | ncurses 客户端 | 11 | 无 | 上下分屏（消息区 / 输入区），输入输出各一线程 |
| P1 | 槽位映射修正 | 13 / 14 | `fd%N` 碰撞 | 线性探测空闲槽 + `fd→slot` 映射表 |
| P2 | 线程池增强 | 9 | 硬编码 | 线程数参数化 + `stop` 标志 + `pthread_cond_broadcast` 唤醒退出 |
| P2 | 事件上下文对象 | 13 | 裸 fd | `epoll_event.data.ptr` 指向连接对象，携带缓冲与状态 |

---

## 14. 环境要求

- **操作系统**：Linux（Ubuntu 20.04+ / CentOS 7+）或 Windows + WSL2
- **编译器**：gcc 7+（需支持 `-pthread`）
- **测试脚本**：Python 3.6+（仅用标准库 `socket` / `threading`）
- **端口**：8080（需未被占用）

---

## 许可

本项目为课程实践作业，可自由参考学习。
