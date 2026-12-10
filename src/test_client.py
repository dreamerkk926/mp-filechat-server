import socket
import threading
import time

# 并发客户端数量
CONCURRENT_CLIENTS = 100 
HOST = '127.0.0.1'
PORT = 8080

def client_task(client_id):
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        s.settimeout(5.0) # 增加超时时间，防止因为服务器卡死导致脚本一直挂着
        s.connect((HOST, PORT))
        
        # 【核心改动】每个客户端发两次消息，测试 EPOLLONESHOT 重新激活是否生效
        for round_num in range(1, 3):
            msg = f"Client {client_id} Round {round_num}"
            s.sendall(msg.encode('utf-8'))
            
            data = s.recv(1024)
            if data.decode('utf-8') == msg:
                # 只有两次都成功才算过关
                if round_num == 2:
                    print(f"[+] Client {client_id} 2 rounds OK")
            else:
                print(f"[-] Client {client_id} Mismatch! Sent: {msg}, Got: {data.decode('utf-8')}")
                break
                
        s.close()
    except socket.timeout:
        print(f"[!] Client {client_id} Timeout! 可能是 epoll 的 ONESHOT 没有重新注册导致第二次读卡死。")
    except Exception as e:
        print(f"[!] Client {client_id} Error: {e}")

def main():
    threads = []
    print(f"Starting {CONCURRENT_CLIENTS} concurrent clients, each sending 2 rounds...")
    start_time = time.time()
    
    for i in range(CONCURRENT_CLIENTS):
        t = threading.Thread(target=client_task, args=(i,))
        threads.append(t)
        t.start()
        
    for t in threads:
        t.join()
        
    print(f"Test finished in {time.time() - start_time:.2f} seconds.")

if __name__ == "__main__":
    main()