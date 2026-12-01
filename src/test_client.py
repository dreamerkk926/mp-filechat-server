import socket
import threading
import time

# 根据你的连接池上限（POOL_SIZE）设置并发数，建议比 POOL_SIZE 大
CONCURRENT_CLIENTS = 200 
HOST = '127.0.0.1'
PORT = 8080

def client_task(client_id):
    try:
        # 建立连接
        s = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        s.settimeout(3.0)
        s.connect((HOST, PORT))
        
        # 发送测试数据
        msg = f"Hello from client {client_id}"
        s.sendall(msg.encode('utf-8'))
        
        # 接收回声
        data = s.recv(1024)
        if data.decode('utf-8') == msg:
            print(f"[+] Client {client_id} OK")
        else:
            print(f"[-] Client {client_id} Mismatch!")
            
        s.close()
    except Exception as e:
        print(f"[!] Client {client_id} Error: {e}")

def main():
    threads = []
    print(f"Starting {CONCURRENT_CLIENTS} concurrent clients...")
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
