#include <iostream>
#include <string>
#include <vector>
#include <cstring>
#include <cctype>
#include <unistd.h>
#ifndef _WIN32
	#include <sys/socket.h>
	#include <netinet/in.h>
	#include <arpa/inet.h>
	#include <dlfcn.h>
#endif
#ifdef _WIN32
	#define dlclose(x) //В Windows просто игнориуем закрытие несуществующей библиотеки
#endif
#include <signal.h>
#include "fs_ops.h"
#include "protocol.h"
#include "progress.h"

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

int g_client_sock = -1;
std::string g_tmp_file;

void signal_handler(int sig) {
    if (g_client_sock >= 0) {
        shutdown(g_client_sock, SHUT_RDWR);
        close(g_client_sock);
    }
    if (!g_tmp_file.empty()) {
        fs_remove_file(g_tmp_file.c_str());
    }
    std::cout << "\nOperation aborted by user.\n";
    exit(0);
}

typedef void (*PrintProgressFunc)(long long, long long);

// "C:\file" — это путь с буквой диска, а не "хост C"
static bool looks_like_host(const std::string& s) {
    if (s.size() == 1 && isalpha((unsigned char)s[0])) return false;
    return !s.empty();
}

void parse_host_path(const std::string& input, std::string& ip, std::string& path) {
    size_t pos = input.find(':');
    if (pos != std::string::npos) {
        std::string candidate = input.substr(0, pos);
        if (looks_like_host(candidate)) {
            ip = candidate;
            path = input.substr(pos + 1);
            return;
        }
    }
    ip = "";
    path = input;
}

int main(int argc, char* argv[]) {
	#ifdef _WIN32
		WSADATA wsaData;
			if (WSAStartup(MAKEWORD(2,2), &wsaData) != 0) {
				std::cerr << "WSAStartup failed!\n";
				return 1;
			}
	#endif
    signal(SIGINT, signal_handler);

    int port = DEFAULT_PORT;
    long long chunk_size = DEFAULT_CHUNK;
    std::string src_arg, dst_arg;

    // Ручной парсинг аргументов для поддержки ключей из задания
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "-p" && i + 1 < argc) {
            port = std::stoi(argv[++i]);
        } else if (arg == "-chunk" && i + 1 < argc) {
            chunk_size = std::stoll(argv[++i]);
        } else if (arg == "-src" && i + 1 < argc) {
            src_arg = argv[++i];
        } else if (arg == "-dst" && i + 1 < argc) {
            dst_arg = argv[++i];
        }
    }

    if (src_arg.empty() || dst_arg.empty()) {
        std::cerr << "Usage: client_app -p <port> -chunk <size> -src <IP:PATH | PATH> -dst <PATH | IP:PATH>\n";
        return 1;
    }

	#ifndef _WIN32
		void* lib_handle = dlopen("./libprogress.so", RTLD_LAZY);
		if (!lib_handle) {
			std::cerr << "Cannot load libprogress.so: " << dlerror() << "\n";
			return 1;
		}
		PrintProgressFunc print_progress = (PrintProgressFunc)dlsym(lib_handle, "print_progress");
		if (!print_progress) {
			std::cerr << "Cannot find symbol print_progress\n";
			dlclose(lib_handle);
			return 1;
		}
	#else
		// Windows: libprogress.so не нужна — прогресс-бар встроен в exe (src/progress_win.c)
		void* lib_handle = nullptr;
		(void)lib_handle;
		PrintProgressFunc print_progress = [](long long transferred, long long total) {
			::print_progress(transferred, total);
		};
	#endif

    std::string src_ip, src_path, dst_ip, dst_path;
    parse_host_path(src_arg, src_ip, src_path);
    parse_host_path(dst_arg, dst_ip, dst_path);

    bool is_get_mode = !src_ip.empty();
    std::string target_ip = is_get_mode ? src_ip : dst_ip;
    std::string remote_path = is_get_mode ? src_path : dst_path;
    std::string local_path = is_get_mode ? dst_path : src_path;

    g_client_sock = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in server_addr;
    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(port);
    inet_pton(AF_INET, target_ip.c_str(), &server_addr.sin_addr);

    if (connect(g_client_sock, (struct sockaddr*)&server_addr, sizeof(server_addr)) < 0) {
        perror("Connection failed");
        dlclose(lib_handle);
        return 1;
    }

    char buffer[1024];
    if (is_get_mode) {
        // Бинарный заголовок для GET: размер файла заранее неизвестен,
        // поэтому file_size = 0, а сервер сам пришлёт его в ответе SIZE.
        FileTransferHeader header;
        header.command = to_network_order(CMD_GET);
        header.file_size = to_network_order(0u);
        header.chunk_size = to_network_order(static_cast<uint32_t>(chunk_size));

        write(g_client_sock, (const char*)&header, sizeof(FileTransferHeader));
        write(g_client_sock, remote_path.c_str(), remote_path.length() + 1);

        // Читаем строку ответа по байту до '\n', чтобы не захватить
        // первые байты бинарных данных, если они пришли тем же сегментом.
        size_t line_len = 0;
        while (line_len < sizeof(buffer) - 1) {
            ssize_t r = read(g_client_sock, buffer + line_len, 1);
            if (r <= 0) break;
            if (buffer[line_len] == '\n') break;
            ++line_len;
        }
        buffer[line_len] = '\0';

        long long file_size = 0;
        if (sscanf(buffer, "SIZE %lld", &file_size) != 1) {
            std::cerr << "Server error: " << buffer;
            close(g_client_sock);
            dlclose(lib_handle);
            return 1;
        }

        g_tmp_file = local_path + ".tmp";
        fs_remove_file(g_tmp_file.c_str()); // убрать хвост от прерванной передачи
        std::vector<char> chunk_buf(chunk_size);
        long long received = 0;

        while (received < file_size) {
            size_t to_read = (file_size - received < chunk_size) ? (file_size - received) : chunk_size;
            ssize_t bytes = read(g_client_sock, chunk_buf.data(), to_read);
            if (bytes <= 0) break;
            
            fs_write_chunk(g_tmp_file.c_str(), chunk_buf.data(), bytes, received);
            received += bytes;
            print_progress(received, file_size);
        }

        if (received == file_size && fs_finalize_file(g_tmp_file.c_str(), local_path.c_str()) == 0) {
            std::cout << "\nFile successfully received.\n";
        } else {
            fs_remove_file(g_tmp_file.c_str());
            std::cerr << "\nTransfer incomplete.\n";
        }
    } else {
        long long file_size = fs_get_file_size(local_path.c_str());
        if (file_size < 0) {
            std::cerr << "Local file not found.\n";
            close(g_client_sock);
            dlclose(lib_handle);
            return 1;
        }
		
		
		
        // snprintf(buffer, sizeof(buffer), "PUT %s %lld %lld\n", remote_path.c_str(), file_size, chunk_size);
        // write(g_client_sock, buffer, strlen(buffer));
		
		//Формируем бинарный заголовок
		FileTransferHeader header;
		header.command = to_network_order(CMD_PUT);
		
		//Примечание: для файлов >4GB в продакшене нужен uint64_t, но для текста uint32_t достаточно 
		header.file_size = to_network_order(static_cast<uint32_t>(file_size));
		header.chunk_size = to_network_order(static_cast<uint32_t>(chunk_size));
		
		//2. Отправляем заголовок и путь (с нулевым терминатором, как ждет сервер)
		write(g_client_sock, (const char*)&header, sizeof(FileTransferHeader));
		write(g_client_sock, remote_path.c_str(), remote_path.length() + 1);
		
		// 3. Читаем ответ сервера

        ssize_t n = read(g_client_sock, buffer, sizeof(buffer) - 1);
		
		if (n > 0) {
			buffer[n] = '\0';

			if (strncmp(buffer, "READY", 5) != 0) {
				std::cerr << "Server error: " << buffer;
				close(g_client_sock);
				dlclose(lib_handle);
				return 1;
			}
		} else {
			std::cerr << "Server disconnected unexpectedly\n";
			close(g_client_sock);
			dlclose(lib_handle);
			return 1;
		}

        std::vector<char> chunk_buf(chunk_size);
        long long sent = 0;

        while (sent < file_size) {
            ssize_t bytes = fs_read_chunk(local_path.c_str(), chunk_buf.data(), chunk_size, sent);
            if (bytes <= 0) break;
            if (write(g_client_sock, chunk_buf.data(), bytes) != bytes) break;
            sent += bytes;
            print_progress(sent, file_size);
        }

        n = read(g_client_sock, buffer, sizeof(buffer) - 1);
        if (n < 0) n = 0;
        buffer[n] = '\0';

        if (strncmp(buffer, "DONE", 4) == 0) {
            std::cout << "\nFile successfully sent.\n";
        } else {
            std::cerr << "\nServer failed to save file.\n";
        }
    }

    close(g_client_sock);
    dlclose(lib_handle);
	
	#ifdef _WIN32
		WSACleanup();
	#endif
	
    return 0;
}
