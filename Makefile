HOST_CC     := gcc
WIN_CC      := x86_64-w64-mingw32-gcc
CFLAGS      := -O2 -std=c11 -Wall -Wextra

ifeq ($(OS),Windows_NT)
  WIN_CC    := gcc
  TARGET_OS ?= windows
else
  TARGET_OS ?= linux
endif

ifeq ($(TARGET_OS),windows)
  TOOL_CC   := $(WIN_CC)
  TOOL_LDFLAGS := -static-libgcc
  BIN       := patcher.exe
  RPF_BIN   := rpf_tool.exe
else
  TOOL_CC   := $(HOST_CC)
  TOOL_LDFLAGS :=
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

.PHONY: all windows linux minhook gta6-explorer sixng clean

all: minhook gta6-explorer sixng $(BIN) $(RPF_BIN) $(EX_ASI)

windows:
	$(MAKE) TARGET_OS=windows all

linux:
	$(MAKE) TARGET_OS=linux all

minhook:
	@if [ ! -d "minhook" ]; then git clone --depth 1 https://github.com/TsudaKageyu/minhook.git minhook; fi

gta6-explorer:
	@if [ ! -d "gta6-explorer/gta6x" ]; then git submodule update --init --recursive gta6-explorer; fi

sixng:
	@if [ ! -d "SixNG/crates" ]; then git submodule update --init --recursive SixNG; fi

$(GEN_DIR):
	mkdir -p $(GEN_DIR)

$(TPL_DLL): $(DLL_SRCS) stub.def | $(GEN_DIR)
	$(WIN_CC) $(CFLAGS) -s -Iminhook/include -Isdk -Isrc $(DLL_SRCS) stub.def -o $(TPL_DLL) -shared -lpsapi -static-libgcc

$(EMB_HDR): $(TPL_DLL) | $(GEN_DIR)
	xxd -i $(TPL_DLL) > $(EMB_HDR)

$(BIN): bin.c src/logo.c $(EMB_HDR)
	$(TOOL_CC) $(CFLAGS) -I$(GEN_DIR) -Isrc -Isdk bin.c src/logo.c -o $(BIN) $(TOOL_LDFLAGS)

$(EX_ASI): sdk/example/test.c sdk/game.h | $(GEN_DIR)
	$(WIN_CC) $(CFLAGS) -Isdk sdk/example/test.c -o $(EX_ASI) -shared -static-libgcc

$(RPF_BIN): tools/rpf_tool.c
	$(TOOL_CC) $(CFLAGS) tools/rpf_tool.c -o $(RPF_BIN) $(TOOL_LDFLAGS)

clean:
	rm -f $(TPL_DLL) $(EMB_HDR) $(EX_ASI) patcher rpf_tool patcher.exe rpf_tool.exe
