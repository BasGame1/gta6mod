HOST_CC     := gcc
WIN_CC      := x86_64-w64-mingw32-gcc
CFLAGS      := -O2 -std=c11 -Wall -Wextra

ifeq ($(OS),Windows_NT)
  WIN_CC    := gcc
  BIN       := patcher.exe
else
  BIN       := patcher
endif

GEN_DIR     := gen
TPL_DLL     := $(GEN_DIR)/template_proxy.dll
EMB_HDR     := $(GEN_DIR)/embedded_dll.h

DLL_SRCS    := src/dllmain.c src/hooker.c src/logger.c \
               minhook/src/buffer.c minhook/src/hook.c \
               minhook/src/trampoline.c minhook/src/hde/hde64.c

.PHONY: all minhook clean

all: minhook $(BIN)

minhook:
	@if [ ! -d "minhook" ]; then git clone --depth 1 https://github.com/TsudaKageyu/minhook.git minhook; fi

$(GEN_DIR):
	mkdir -p $(GEN_DIR)

$(TPL_DLL): $(DLL_SRCS) stub.def | $(GEN_DIR)
	$(WIN_CC) $(CFLAGS) -Iminhook/include $(DLL_SRCS) stub.def -o $(TPL_DLL) -shared -lpsapi -static-libgcc

$(EMB_HDR): $(TPL_DLL) | $(GEN_DIR)
	xxd -i $(TPL_DLL) > $(EMB_HDR)

$(BIN): bin.c $(EMB_HDR)
	$(HOST_CC) $(CFLAGS) -I$(GEN_DIR) bin.c -o $(BIN)

clean:
	rm -rf $(GEN_DIR) $(BIN) patcher.exe
