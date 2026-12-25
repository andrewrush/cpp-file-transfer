#include <iostream>
#include <thread>
#include <vector>
#include <set>
#include <mutex>
#include <string>
#include <cstring>
#include <unistd.h>
#ifndef _WIN32
	#include <sys/socket.h>
	#include <netinet/in.h>
	#include <arpa/inet.h>
#endif
#include <signal.h>
#include "fs_ops.h"
#include "protocol.h"

#ifdef _WIN32
	#include <winsock2.h>
	#include <ws2tcpip.h>
	#define read(fd, buf, count) recv(fd, buf, count, 0)
	#define write(fd, buf, count) send(fd, buf, count, 0)
	#define close(fd) closesocket(fd)
	#define SHUT_RDWR SD_BOTH
	#define setsockopt(fd, lvl, opt, val, len)  setsockopt(fd, lvl, opt, (const char*)(val), len)
#else
	#include <unistd.h>
#endif


#define DEFAULT_PORT 8080
#define DEFAULT_CHUNK 4096

volatile sig_atomic_t g_stop = 0;
std::mutex g_sock_mutex;
std::set<int> g_active_sockets;
int g_listen_sock = -1; // слушающий сокет: закрывается в обработчике SIGINT, чтобы разбудить accept()

void signal_handler(int sig) {
    g_stop = 1;
    std::lock_guard<std::mutex> lock(g_sock_mutex);
    if (g_listen_sock >= 0) {
        shutdown(g_listen_sock, SHUT_RDWR);
        close(g_listen_sock);
        g_listen_sock = -1;
    }
    for (int s : g_active_sockets) {
        shutdown(s, SHUT_RDWR);
        close(s);
    }
}

void register_socket(int sock) {
    std::lock_guard<std::mutex> lock(g_sock_mutex);
    g_active_sockets.insert(sock);
}

void unregister_socket(int sock) {
    std::lock_guard<std::mutex> lock(g_sock_mutex);
    g_active_sockets.erase(sock);
}

void handle_client(int client_sock) {
    register_socket(client_sock);
    // char buffer[1024];
    // ssize_t n = read(client_sock, buffer, sizeof(buffer) - 1);
    // if (n <= 0) {
        // unregister_socket(client_sock);
        // close(client_sock);
        // return;
    // }
    // buffer[n] = '\0';

    // char command[10], filepath[512];
    // long long file_size = 0, chunk_size = DEFAULT_CHUNK;

    // int parsed = sscanf(buffer, "%9s %511s %lld %lld", command, filepath, &file_size, &chunk_size);
    // if (parsed < 2) {
        // const char* err = "ERROR Invalid request\n";
        // write(client_sock, err, strlen(err));
        // unregister_socket(client_sock);
        // close(client_sock);
        // return;
    // }
	
	FileTransferHeader header;
	// читаем ровно размер нашей структуры, ни байтом больше
	ssize_t n = read(client_sock, (char*)&header, sizeof(FileTransferHeader));
	
	if (n != sizeof(FileTransferHeader)) {
		
		const char* err = "ERROR Invalid header size\n";
		write(client_sock, err, strlen(err));
		unregister_socket(client_sock);
		close(client_sock);
		return;
	}
	
	// Конвертация из сетевого порядка байтов (Big Endian) в порядок хоста
	uint32_t cmd = to_host_order(header.command);
	uint32_t f_size = to_host_order(header.file_size);
	uint32_t c_size = to_host_order(header.chunk_size);
	
	// Наша защита от DDoS: размер чанка проверяем всегда,
	// а размер файла — только для PUT (в GET он ещё неизвестен и равен 0)
	if (c_size == 0 || c_size > (1024*1024)) {
		const char* err_msg = "ERROR Invalid size parameters\n";
		write(client_sock, err_msg, strlen(err_msg));
		unregister_socket(client_sock);
		close(client_sock);
		return;
	}
	
	// Чтение пути к файлу: строка с нулевым терминатором может прийти частями
	char filepath[512] = {0};
	size_t path_len = 0;
	while (path_len < sizeof(filepath) - 1) {
		ssize_t got = read(client_sock, filepath + path_len, sizeof(filepath) - 1 - path_len);
		if (got <= 0) break;
		size_t prev = path_len;
		path_len += (size_t)got;
		bool terminated = false;
		for (size_t i = prev; i < path_len; ++i) {
			if (filepath[i] == '\0') { terminated = true; break; }
		}
		if (terminated) break;
	}
	if (path_len == 0) {
		unregister_socket(client_sock);
		close(client_sock);
		return;
	}
	
	// if (file_size < 0 || chunk_size <= 0 || chunk_size > (1024*1024)) {
		// const char* err_msg = "ERROR Invalid size parameters\n";
		// write(client_sock, err_msg, strlen(err_msg));
		// unregister_socket(client_sock);
		// close(client_sock);
		// return;
	// }

    // if (strcmp(command, "GET") == 0) {
	if (cmd == CMD_GET) {	
        long long size = fs_get_file_size(filepath);
        if (size < 0) {
            const char* err = "ERROR File not found\n";
            write(client_sock, err, strlen(err));
        } else {
            char resp[64];
            snprintf(resp, sizeof(resp), "SIZE %lld\n", size);
            write(client_sock, resp, strlen(resp));

            std::vector<char> chunk_buf(c_size);
            long long sent = 0;
            while (sent < size && !g_stop) {
                ssize_t bytes = fs_read_chunk(filepath, chunk_buf.data(), c_size, sent);
                if (bytes <= 0) break;
                if (write(client_sock, chunk_buf.data(), bytes) != bytes) break;
                sent += bytes;
            }
        }
     } 
	//else if (strcmp(command, "PUT") == 0 && parsed >= 3) {
	else if (cmd == CMD_PUT) {
		if (f_size == 0) {
			const char* err_msg = "ERROR Invalid size parameters\n";
			write(client_sock, err_msg, strlen(err_msg));
			unregister_socket(client_sock);
			close(client_sock);
			return;
		}
	
        // const char* ready = "READY\n";
        // write(client_sock, ready, strlen(ready));

        // std::string tmp_path = std::string(filepath) + ".tmp";
        // std::vector<char> chunk_buf(chunk_size);
        // long long received = 0;
        // bool success = true;

        // while (received < file_size && !g_stop) {
            // size_t to_read = (file_size - received < chunk_size) ? (file_size - received) : chunk_size;
            // ssize_t bytes = read(client_sock, chunk_buf.data(), to_read);
            // if (bytes <= 0) { success = false; break; }
            
            // if (fs_write_chunk(tmp_path.c_str(), chunk_buf.data(), bytes, received) != bytes) {
                // success = false; break;
            // }
            // received += bytes;
        // }

        // if (success && received == file_size) {
            // fs_finalize_file(tmp_path.c_str(), filepath);
            // const char* done = "DONE\n";
            // write(client_sock, done, strlen(done));
        // } else {
            // fs_remove_file(tmp_path.c_str());
            // const char* err = "ERROR Transfer failed\n";
            // write(client_sock, err, strlen(err));
        // }
    // } else {
        // const char* err = "ERROR Unknown command\n";
        // write(client_sock, err, strlen(err));
    // }
	
	    const char* ready = "READY\n";
        write(client_sock, ready, strlen(ready));

        std::string tmp_path = std::string(filepath) + ".tmp";
        fs_remove_file(tmp_path.c_str()); // убрать хвост от прерванной передачи
        std::vector<char> chunk_buf(c_size);
        long long received = 0;
        bool success = true;

        while (received < f_size && !g_stop) {
            size_t to_read = (f_size - received < c_size) ? (f_size - received) : c_size;
            ssize_t bytes = read(client_sock, chunk_buf.data(), to_read);
            if (bytes <= 0) { success = false; break; }
            
            if (fs_write_chunk(tmp_path.c_str(), chunk_buf.data(), bytes, received) != bytes) {
                success = false; break;
            }
            received += bytes;
        }

        if (success && received == f_size && fs_finalize_file(tmp_path.c_str(), filepath) == 0) {
            const char* done = "DONE\n";
            write(client_sock, done, strlen(done));
        } else {
            fs_remove_file(tmp_path.c_str());
            const char* err = "ERROR Transfer failed\n";
            write(client_sock, err, strlen(err));
        }
    } else {
        const char* err = "ERROR Unknown command\n";
        write(client_sock, err, strlen(err));
    }
	
	
    unregister_socket(client_sock);
    close(client_sock);
}

int main(int argc, char* argv[]) {
	#ifdef _WIN32
		WSADATA wsaData;
			if (WSAStartup(MAKEWORD(2,2), &wsaData) != 0) {
				std::cerr << "WSAStartup failed!\n";
				return 1;
			}
	#endif
	
    int port = DEFAULT_PORT;

    // Ручной парсинг для поддержки ключей из задания
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "-p" && i + 1 < argc) {
            port = std::stoi(argv[++i]);
        } else if (arg == "-src" && i + 1 < argc) {
            ++i; // Игнорируем, но принимаем для совместимости с Примером 1
        } else if (arg == "-dst" && i + 1 < argc) {
            ++i; // Игнорируем
        }
    }

    signal(SIGINT, signal_handler);

    int server_sock = socket(AF_INET, SOCK_STREAM, 0);
    int optval = 1;
    setsockopt(server_sock, SOL_SOCKET, SO_REUSEADDR, &optval, sizeof(optval));

    struct sockaddr_in server_addr;
    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = INADDR_ANY;
    server_addr.sin_port = htons(port);

    if (bind(server_sock, (struct sockaddr*)&server_addr, sizeof(server_addr)) < 0) {
        perror("Bind failed");
        return 1;
    }

    if (listen(server_sock, 10) < 0) {
        perror("Listen failed");
        return 1;
    }

    g_listen_sock = server_sock;
    // обработчик SIGINT мог сработать до этого места — тогда сокет уже закрыт
    if (g_stop) {
        g_listen_sock = -1;
        close(server_sock);
    }

    if (!g_stop) {
        std::cout << "Server listening on port " << port << "\n";
    }

    std::vector<std::thread> threads;

    while (!g_stop) {
        struct sockaddr_in client_addr;
        socklen_t client_len = sizeof(client_addr);
        
        int client_sock = accept(server_sock, (struct sockaddr*)&client_addr, &client_len);
        if (client_sock < 0) {
            if (g_stop) break;
            continue;
        }
        
        threads.emplace_back(handle_client, client_sock);
        threads.back().detach();
    }

    {
        std::lock_guard<std::mutex> lock(g_sock_mutex);
        if (g_listen_sock >= 0) {
            close(g_listen_sock);
            g_listen_sock = -1;
        }
    }
    std::cout << "\nServer stopped.\n";
	
	#ifdef _WIN32
		WSACleanup();
	#endif
	
    return 0;
}
