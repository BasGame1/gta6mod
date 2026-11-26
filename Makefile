HOST_CC     := gcc
WIN_CC      := x86_64-w64-mingw32-gcc
CFLAGS      := -O2 -std=c11 -Wall -Wextra

ifeq ($(OS),Windows_NT)
  WIN_CC    := gcc
  BIN       := patcher.exe
else
  BIN       := patcher
endif

DLL_SRCS    := src/dllmain.c src/hook.c src/logger.c \
               minhook/src/buffer.c minhook/src/hook.c \
               minhook/src/trampoline.c minhook/src/hde/hde64.c

.PHONY: all minhook clean

all: minhook $(BIN)

minhook:
	@if [ ! -d "minhook" ]; then git clone --depth 1 https://github.com/TsudaKageyu/minhook.git minhook; fi

template_proxy.dll: $(DLL_SRCS) stub.def
	$(WIN_CC) $(CFLAGS) -Iminhook/include $(DLL_SRCS) src/stub.def -o template_proxy.dll -shared -lpsapi -static-libgcc

src/embedded_dll.h: template_proxy.dll
	xxd -i template_proxy.dll > src/embedded_dll.h

$(BIN): patcher.c src/embedded_dll.h
	$(HOST_CC) $(CFLAGS) bin.c -o $(BIN)

clean:
	rm -f patcher patcher.exe template_proxy.dll src/embedded_dll.h
