CXX ?= g++
CC ?= gcc
CXXFLAGS = -Wall -O2 -std=c++17 -Iinclude
CFLAGS = -Wall -O2 -fPIC -Iinclude

# Определяем операционную систему
ifeq ($(OS),Windows_NT)
	EXE_EXT = .exe
	# Windows: статическая линковка, Winsock подключаем напрямую
	PLATFORM_LDFLAGS = -lws2_32 -static -static-libgcc -static-libstdc++
	FS_SRC = src/fs_ops.c
	PROGRESS_SRC = src/progress_win.c
	FS_LINK =
	LIBS_TARGETS =
else
	EXE_EXT =
	# Linux/Termux: libfs_ops.so — раннее связывание, libprogress.so — позднее (dlopen)
	PLATFORM_LDFLAGS = -lpthread -ldl -lm
	FS_SRC =
	PROGRESS_SRC =
	FS_LINK = -L. -lfs_ops
	LIBS_TARGETS = libfs_ops.so libprogress.so
endif

all: $(LIBS_TARGETS) server$(EXE_EXT) client$(EXE_EXT)

libfs_ops.so: src/fs_ops.c include/fs_ops.h
	$(CC) $(CFLAGS) -shared -o $@ $<

libprogress.so: src/progress.c include/progress.h
	$(CC) $(CFLAGS) -shared -o $@ $<

server$(EXE_EXT): src/server.cpp $(FS_SRC) $(PROGRESS_SRC) $(LIBS_TARGETS)
	$(CXX) $(CXXFLAGS) src/server.cpp $(FS_SRC) $(PROGRESS_SRC) -o $@ $(FS_LINK) $(PLATFORM_LDFLAGS)

client$(EXE_EXT): src/client.cpp $(FS_SRC) $(PROGRESS_SRC) $(LIBS_TARGETS)
	$(CXX) $(CXXFLAGS) src/client.cpp $(FS_SRC) $(PROGRESS_SRC) -o $@ $(FS_LINK) $(PLATFORM_LDFLAGS)

clean:
	rm -f server$(EXE_EXT) client$(EXE_EXT) *.o *.so *.tmp
