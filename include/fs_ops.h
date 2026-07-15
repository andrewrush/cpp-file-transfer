#ifndef FS_OPS_H
#define FS_OPS_H

#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

long long fs_get_file_size(const char* path);
ssize_t fs_read_chunk(const char* path, void* buffer, size_t size, off_t offset);
ssize_t fs_write_chunk(const char* path, const void* buffer, size_t size, off_t offset);
int fs_finalize_file(const char* tmp_path, const char* final_path);
int fs_remove_file(const char* path);

#ifdef __cplusplus
}
#endif

#endif
