# 编译器
CC = gcc
# 编译选项：开启警告，加入多线程/多进程必需库
CFLAGS = -Wall -Wextra -g -pthread
# 需要链接的库
LIBS = -pthread

# 路径配置
SRC_DIR = src
BUILD_DIR = build
TARGET = $(BUILD_DIR)/server

# 自动查找 src 目录下的所有 .c 文件
SRCS = $(wildcard $(SRC_DIR)/*.c)
# 将 .c 替换为 build 目录下的 .o
OBJS = $(patsubst $(SRC_DIR)/%.c, $(BUILD_DIR)/%.o, $(SRCS))

# 默认目标
all: $(TARGET)

# 链接
$(TARGET): $(OBJS)
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS) -o $@ $^ $(LIBS)

# 编译每个 .c 文件到 build 目录
$(BUILD_DIR)/%.o: $(SRC_DIR)/%.c
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS) -c $< -o $@

# 清理构建产物
clean:
	rm -rf $(BUILD_DIR)

.PHONY: all clean