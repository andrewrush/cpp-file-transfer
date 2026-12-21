#include "fs_ops.h"
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdio.h>

// На Windows fopen/open по умолчанию текстовые: байт 0x1A (Ctrl-Z)
// обрывает чтение как EOF, а CRLF преобразуется. Для бинарных файлов
// обязательно открывать с O_BINARY (на POSIX его нет — считаем нулём).
#ifndef O_BINARY
	#define O_BINARY 0
#endif

#ifdef _WIN32
	#include <io.h>
	#include <fcntl.h>
	#include <windows.h>
	
	#ifndef pread
		static inline ssize_t pread(int fd, void* buf, size_t count, off_t offset) {
			off_t cur = _lseek(fd, 0, SEEK_CUR);
			_lseek(fd, offset, SEEK_SET);
			ssize_t res = _read(fd, buf, count);
			_lseek(fd, cur, SEEK_SET);
			return res;
		}
	#endif
	
	#ifndef pwrite
		static inline ssize_t pwrite(int fd, const void* buf, size_t count, off_t offset) {
			off_t cur = _lseek(fd, 0, SEEK_CUR);
			_lseek(fd, offset, SEEK_SET);
			ssize_t res = _write(fd, buf, count);
			_lseek(fd, cur, SEEK_SET);
			return res;
		}
	#endif
#endif

long long fs_get_file_size(const char* path) {
    struct stat st;
    if (stat(path, &st) == 0) return st.st_size;
    return -1;
}

ssize_t fs_read_chunk(const char* path, void* buffer, size_t size, off_t offset) {
    int fd = open(path, O_RDONLY | O_BINARY);
    if (fd < 0) return -1;
    ssize_t bytes = pread(fd, buffer, size, offset);
    close(fd);
    return bytes;
}

ssize_t fs_write_chunk(const char* path, const void* buffer, size_t size, off_t offset) {
    int fd = open(path, O_WRONLY | O_CREAT | O_BINARY, 0644);
    if (fd < 0) return -1;
    ssize_t bytes = pwrite(fd, buffer, size, offset);
    close(fd);
    return bytes;
}

int fs_finalize_file(const char* tmp_path, const char* final_path) {
#ifdef _WIN32
    // В отличие от POSIX, rename() в Windows не перезаписывает существующий файл
    return MoveFileExA(tmp_path, final_path, MOVEFILE_REPLACE_EXISTING) ? 0 : -1;
#else
    return rename(tmp_path, final_path);
#endif
}

int fs_remove_file(const char* path) {
    return remove(path);
}
