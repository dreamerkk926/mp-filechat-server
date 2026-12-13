import socket
import threading
import time

HOST = '127.0.0.1'
PORT = 8080

def receive_messages(sock, name):
    """持续接收服务器广播的消息"""
    while True:
        try:
            data = sock.recv(1024)
            if not data:
                print(f"[{name}] 连接已断开")
                break
            print(f"[{name} 收到消息]: {data.decode('utf-8').strip()}")
        except Exception as e:
            break

def client_task(name, messages):
    """客户端任务：连接 -> 改名 -> 发消息"""
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        s.connect((HOST, PORT))
        
        # 启动接收线程
        recv_thread = threading.Thread(target=receive_messages, args=(s, name))
        recv_thread.daemon = True
        recv_thread.start()

        time.sleep(0.5) # 等待连接建立

        # 1. 发送改名指令 (注意：必须带上 \n)
        nick_cmd = f'{{"name":"{name}"}}\n'
        s.sendall(nick_cmd.encode('utf-8'))
        time.sleep(0.5) # 等待改名广播

        # 2. 发送聊天消息
        for msg in messages:
            send_msg = f'{{"msg":"{msg}"}}\n'
            s.sendall(send_msg.encode('utf-8'))
            time.sleep(1) # 模拟打字间隔

        time.sleep(2) # 停留一会看别人发的消息
        s.close()
    except Exception as e:
        print(f"[{name}] Error: {e}")

def main():
    print("=== 开始聊天室功能测试 ===")
    
    # 定义三个用户的发言剧本
    alice_msgs = ["大家好，我是Alice", "今天天气不错啊"]
    bob_msgs = ["Hello Alice", "确实天气很好"]
    charlie_msgs = ["你们在聊啥呢？", "带我一个"]

    # 创建线程并发连接
    t1 = threading.Thread(target=client_task, args=("Alice", alice_msgs))
    t2 = threading.Thread(target=client_task, args=("Bob", bob_msgs))
    t3 = threading.Thread(target=client_task, args=("Charlie", charlie_msgs))

    t1.start()
    time.sleep(0.5)
    t2.start()
    time.sleep(0.5)
    t3.start()

    t1.join()
    t2.join()
    t3.join()

    print("=== 测试结束 ===")

if __name__ == "__main__":
    main()