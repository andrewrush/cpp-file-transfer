CXX = g++
CXXFLAGS = -Wall -O2 -std=c++17 -Iinclude
LDFLAGS =

# Определяем операционную систему
ifeq ($(OS),Windows_NT)
	EXE_EXT = .exe
	LDFLAGS += -lws2_32 -static -static-libgcc -static-libstdc++
else
	EXE_EXT =
	LDFLAGS += -lpthread
endif

all: server$(EXE_EXT) client$(EXE_EXT)

server$(EXE_EXT): src/server.cpp src/fs_ops.c src/progress.c
	$(CXX) $(CXXFLAGS) src/server.cpp src/fs_ops.c src/progress.c -o server$(EXE_EXT) $(LDFLAGS)

client$(EXE_EXT): src/client.cpp src/fs_ops.c src/progress.c
	$(CXX) $(CXXFLAGS) src/client.cpp src/fs_ops.c src/progress.c -o client$(EXE_EXT) $(LDFLAGS)

clean:
	rm -f server$(EXE_EXT) client$(EXE_EXT) *.o