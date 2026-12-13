import socket

PORT = 9090
server = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
server.bind(('127.0.0.1', PORT))
server.listen(5)
print(f"[BACKEND REMOTO SIMULADO] Activo en el puerto {PORT}...")

while True:
    conn, _ = server.accept()
    conn.close()