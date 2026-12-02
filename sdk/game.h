#ifndef GAME_SDK_H
#define GAME_SDK_H

#define MODLOADER_API_VERSION 1

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#if !defined(_WIN32) && !defined(__cdecl)
#define __cdecl
#endif

#ifndef SCRIPTS
#define SCRIPTS false
#endif

typedef enum {
    X_BOOT      = 0, /* Run immediately on game startup */
    X_LOADASSET = 1, /* Run when a specific asset filename is loaded */
    X_EVENT     = 2, /* Run when a specific game event fires */
    X_LOADCODE  = 3  /* Run after another specific code loads */
} ExecTrigger;

typedef enum {
    EVT_START_GAME     = 0,
    EVT_DEATH          = 1,
    EVT_PICKUP         = 2,
    EVT_DROP           = 3,
    EVT_BUY            = 4,
    EVT_MONEY_DECREASE = 5,
    EVT_MONEY_INCREASE = 6,
    EVT_DAY_START      = 7,
    EVT_NIGHT_START    = 8,
    EVT_NPC_SPAWNED    = 9,
    EVT_CUSTOM         = 10
} GameEventType;

typedef void (__cdecl *ModCallbackFn)(void *user_data);
typedef void (__cdecl *ActionCallbackFn)(GameEventType type, int64_t value, const char *detail, void *user_data);

typedef struct {
    uint32_t api_version;
    bool     (*load_assets)(const char *asset_path);
    bool     (*load_code)(const char *code_path, ExecTrigger trigger, const char *filter_arg);
    bool     (*script)(const char *script_path, bool caller_allows_scripts);
    uint64_t (*on_start_game)(ModCallbackFn cb, void *user_data);
    uint64_t (*on_death)(ModCallbackFn cb, void *user_data);
    uint64_t (*on_action)(GameEventType action_type, ActionCallbackFn cb, void *user_data);
    uint64_t (*on_env_action)(GameEventType env_type, ActionCallbackFn cb, void *user_data);
    uint64_t (*spawn_npc)(const char *npc_model, float x, float y, float z);
    uint64_t (*spawn)(const char *entity_name, float x, float y, float z);
    bool     (*money)(int64_t delta);
    bool     (*day)(void);
    bool     (*night)(void);
    bool     (*tp)(float x, float y, float z);
    bool     (*hook)(uintptr_t rva_or_addr, void *detour_fn, void **original_fn);
    bool     (*destroy)(uint64_t handle);
    bool     (*destroy_fun)(void *target_addr);
    void     (*debug)(bool enable);
    void     (*get_player_pos)(float *out_x, float *out_y, float *out_z);
    float    (*get_fps)(void);
    void     (*log)(const char *msg);
    bool     (*stat_set)(const char *stat_name, int32_t value);
    bool     (*stat_add)(const char *stat_name, int32_t delta);
} GameAPI;

#ifndef MODLOADER_INTERNAL
#if defined(__GNUC__) || defined(__clang__)
static const GameAPI *g_api __attribute__((unused)) = NULL;
#else
static const GameAPI *g_api = NULL;
#endif
#define load_assets(path)                 (g_api->load_assets((path)))
#define load_code(path, trig, arg)        (g_api->load_code((path), (trig), (arg)))
#define script(path)                      (g_api->script((path), (SCRIPTS)))
#define start_game(cb, ud)                (g_api->on_start_game((cb), (ud)))
#define death(cb, ud)                     (g_api->on_death((cb), (ud)))
#define action(type, cb, ud)              (g_api->on_action((type), (cb), (ud)))
#define env_action(type, cb, ud)          (g_api->on_env_action((type), (cb), (ud)))
#define spawn_npc(model, x, y, z)         (g_api->spawn_npc((model), (x), (y), (z)))
#define spawn(item, x, y, z)              (g_api->spawn((item), (x), (y), (z)))
#define money(delta)                      (g_api->money((delta)))
#define day()                             (g_api->day())
#define night()                           (g_api->night())
#define tp(x, y, z)                       (g_api->tp((x), (y), (z)))
#define hook(addr, detour, orig)          (g_api->hook((addr), (detour), (orig)))
#define destroy(handle)                   (g_api->destroy((handle)))
#define destroy_fun(addr)                 (g_api->destroy_fun((addr)))
#define debug(enable)                     (g_api->debug((enable)))
#define stat_set(name, val)               (g_api->stat_set((name), (val)))
#define stat_add(name, delta)             (g_api->stat_add((name), (delta)))
#endif /* MODLOADER_INTERNAL */

#ifdef _WIN32
  #define MOD_EXPORT __declspec(dllexport)
#else
  #define MOD_EXPORT
#endif

MOD_EXPORT void __cdecl Mod_Entry(const GameAPI *api);

#ifdef __cplusplus
}
#endif

#endif /* GAME_SDK_H */
