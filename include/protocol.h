#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <cstdint>

// Кроссплатформенные заголовки для сетевых функций
#ifdef _WIN32
	#include <winsock2.h>
	#ifdef _MSC_VER
		#pragma comment(lib, "ws2_32.lib")
	#endif
#else
	#include <arpa/inet.h>
#endif

// Выравнивание структуры в 1 байт, чтобы избежать дыр в памяти (padding)
#pragma pack(push, 1)
struct FileTransferHeader {
	uint32_t command;		// Например, 1 = send, 2 = ACK
	uint32_t file_size;		// размер текущего файла в байтах
	uint32_t chunk_size; 	// размер текущего чанка
};
#pragma pack(pop)

// Вспомогательные функции для безопасной сетевой сериализации
inline uint32_t to_network_order(uint32_t host_value) {
	return htonl(host_value);
}

inline uint32_t to_host_order(uint32_t network_value) {
	return ntohl(network_value);
}

constexpr uint32_t CMD_GET = 1;
constexpr uint32_t CMD_PUT = 2;


#endif // PROTOCOL_H