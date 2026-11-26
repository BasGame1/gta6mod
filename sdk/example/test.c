#define SCRIPTS true
#include "../game.h"

static uint64_t g_deathWatchdog = 0;

static void on_player_died(void *user_data) {
    (void)user_data;
    g_api->log("[ExampleMod] Player died! Refilling cash and setting day.");
    money(1000);
    day();
}

static void on_money_changed(GameEventType type, int64_t value, const char *detail, void *user_data) {
    (void)type; (void)value; (void)detail; (void)user_data;
    g_api->log("[ExampleMod] Money event triggered.");
}

MOD_EXPORT void __cdecl Mod_Entry(const GameAPI *api) {
    g_api = api;

    /* Enable live interactive debug console & FPS/Pos HUD */
    debug(true);

    /* Register custom asset override */
    load_assets("mods/my_mod/custom_car.rpf");

    /* Register event watchdogs */
    g_deathWatchdog = death(on_player_died, NULL);
    action(EVT_MONEY_INCREASE, on_money_changed, NULL);

    /* Allowed because #define SCRIPTS true was set above */
    script("mods/my_mod/startup.script");
}
