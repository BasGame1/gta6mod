HOST_CC     := gcc
WIN_CC      := x86_64-w64-mingw32-gcc
CFLAGS      := -O2 -std=c11 -Wall -Wextra

ifeq ($(OS),Windows_NT)
  WIN_CC    := gcc
  BIN       := patcher.exe
  RPF_BIN   := rpf_tool.exe
else
  BIN       := patcher
  RPF_BIN   := rpf_tool
endif

GEN_DIR     := gen
TPL_DLL     := $(GEN_DIR)/template_proxy.dll
EMB_HDR     := $(GEN_DIR)/embedded_dll.h
EX_ASI      := $(GEN_DIR)/example_mod.asi

DLL_SRCS    := src/dllmain.c src/hooker.c src/logger.c \
               src/events.c src/script_vm.c src/console.c src/logo.c src/modzip.c src/menu.c src/texmap.c \
               minhook/src/buffer.c minhook/src/hook.c \
               minhook/src/trampoline.c minhook/src/hde/hde64.c

.PHONY: all minhook clean

all: minhook $(BIN) $(RPF_BIN) $(EX_ASI)

minhook:
	@if [ ! -d "minhook" ]; then git clone --depth 1 https://github.com/TsudaKageyu/minhook.git minhook; fi

$(GEN_DIR):
	mkdir -p $(GEN_DIR)

$(TPL_DLL): $(DLL_SRCS) stub.def | $(GEN_DIR)
	$(WIN_CC) $(CFLAGS) -s -Iminhook/include -Isdk -Isrc $(DLL_SRCS) stub.def -o $(TPL_DLL) -shared -lpsapi -static-libgcc

$(EMB_HDR): $(TPL_DLL) | $(GEN_DIR)
	xxd -i $(TPL_DLL) > $(EMB_HDR)

$(BIN): bin.c src/logo.c $(EMB_HDR)
	$(HOST_CC) $(CFLAGS) -I$(GEN_DIR) -Isrc -Isdk bin.c src/logo.c -o $(BIN)

$(EX_ASI): sdk/example/test.c sdk/game.h | $(GEN_DIR)
	$(WIN_CC) $(CFLAGS) -Isdk sdk/example/test.c -o $(EX_ASI) -shared -static-libgcc

$(RPF_BIN): tools/rpf_tool.c
	$(HOST_CC) $(CFLAGS) tools/rpf_tool.c -o $(RPF_BIN)

clean:
	rm -f $(TPL_DLL) $(EMB_HDR) $(EX_ASI) $(BIN) $(RPF_BIN) patcher.exe rpf_tool.exe
