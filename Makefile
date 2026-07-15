CXX = clang++
CC = clang
CXXFLAGS = -std=c++14 -Wall -O2 -Iinclude
CFLAGS = -Wall -O2 -fPIC -Iinclude
LDFLAGS = -pthread -ldl -lm

all: libfs_ops.so libprogress.so server_app client_app

libfs_ops.so: src/fs_ops.c
	$(CC) $(CFLAGS) -shared -o $@ $<

libprogress.so: src/progress.c
	$(CC) $(CFLAGS) -shared -o $@ $<

server_app: src/server.cpp libfs_ops.so
	$(CXX) $(CXXFLAGS) -o $@ $< -L. -lfs_ops $(LDFLAGS)

client_app: src/client.cpp libfs_ops.so libprogress.so
	$(CXX) $(CXXFLAGS) -o $@ $< -L. -lfs_ops $(LDFLAGS)

clean:
	rm -f *.so server_app client_app *.tmp
