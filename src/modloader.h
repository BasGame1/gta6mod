#ifndef MODLOADER_H
#define MODLOADER_H

#define VERSION 1
#define MODLOADER_INTERNAL
#include "game.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#include <wchar.h>

void logo(void);

#ifdef _WIN32
extern GameAPI g_exposed_api;

HMODULE mod_get_game_module(void);
HMODULE mod_get_self_module(void);
void mod_set_game_module(HMODULE mod);
const wchar_t *mod_get_game_root(void);
void mod_make_rel_path_w(wchar_t *out, size_t cap, const wchar_t *rel);
void mod_make_rel_path_a(char *out, size_t cap, const char *rel);

void log_init(void);
void log_line(const wchar_t *msg);
void log_line_utf8(const char *msg);
void log_close(void);

void hook_install(void);
void hook_remove(void);
bool hook_register_asset(const char *asset_path);
bool hook_add_detour(uintptr_t rva_or_addr, void *detour_fn, void **original_fn);
bool hook_remove_detour(void *target_addr);
uint32_t hook_dump_natives(const char *out_path);
bool hook_call_native(uintptr_t rva, uint64_t a0, uint64_t a1, uint64_t *out_ret);

uint64_t events_register_simple(GameEventType type, ModCallbackFn cb, void *user_data);
uint64_t events_register_action(GameEventType type, ActionCallbackFn cb, void *user_data);
bool events_destroy_handle(uint64_t handle);
void events_fire(GameEventType type, int64_t value, const char *detail);

bool code_load(const char *code_path, ExecTrigger trigger, const char *filter_arg);
bool code_is_supported_ext(const char *path);
void code_notify_asset(const wchar_t *resolved_path);
void code_notify_event(GameEventType type, const char *detail);
void code_notify_boot_dir(void);
void modzip_boot_packages(void);

bool vm_is_script_ext(const char *path);
bool vm_exec_command(const char *line);
bool vm_run_script_file(const char *script_path, bool allowed);

void debug_set_enabled(bool enable);
void debug_update_telemetry_title(void);

void menu_init(void);
void menu_shutdown(void);
void menu_toggle(void);

uint32_t texmap_joaat(const char *s);
void texmap_init(void);
bool texmap_find(const char *name_or_hash, char *out_path, size_t cap, uint32_t *out_entry);
bool texmap_override(const char *name_or_hash, const char *replacement_path);
bool texmap_resolve_gtavi_asset(const char *extracted_path, const char *filename);
void texmap_stats(uint32_t *out_indexed, uint32_t *out_overrides);
#endif

#endif
