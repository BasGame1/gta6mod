#ifndef GAME_NATIVES_H
#define GAME_NATIVES_H

#include <stdint.h>

/* Verified engine/archive/file RVAs from game_scarlett_master.exe */
#define RVA_FN_RESOLVE_PATH        0x011348F0ULL
#define RVA_FN_RDS5_READ           0x00F435F0ULL
#define RVA_FN_RPF9_OPEN           0x00FC21C0ULL
#define RVA_FN_RPF9_READ_HEADER    0x01FB2600ULL
#define RVA_FN_FIDEVICE_GET        0x00968490ULL
#define RVA_FN_FIDEVICE_DSTORAGE   0x028C9460ULL
#define RVA_FN_SCRIPT_STORE_INIT   0x05CD9BA0ULL
#define RVA_FN_AT_STRING_HASH      0x04FC2180ULL

/* Verified gameplay & world/clock RVAs from game_scarlett_master.exe */
#define RVA_FN_SET_TIME_OF_DAY     0x01AB9B20ULL
#define RVA_FN_SET_CLOCK_TIME      0x04EBB720ULL
#define RVA_FN_GET_PLAYER_POS      0x04F93C60ULL
#define RVA_FN_DECODE_SECTOR_POS   0x04DC3790ULL
#define RVA_FN_PLAYER_PED_REF      0x05172940ULL
#define RVA_FN_TELEPORT_PLAYER     0x05C30260ULL
#define RVA_FN_ADD_PLAYER_MONEY    0x009620E0ULL
#define RVA_FN_SET_STAT            0x00638E00ULL
#define RVA_PTR_CLOCK_TIME         0x0AB5CDD0ULL
#define RVA_PTR_PLAYER_PED         0x0AB56E38ULL
#define RVA_PTR_STATS_MGR          0x0A922F98ULL

/* Verified RAGE script native wrappers (scrNativeCallContext *) from build 1.0.2.1 */
#define RVA_FN_NATIVE_PLAYER_PED_ID     0x04504480ULL
#define RVA_FN_NATIVE_SET_ENTITY_COORDS 0x03C13760ULL
#define RVA_FN_NATIVE_GET_ENTITY_COORDS 0x03C09D00ULL

/*
 * Unconfirmed gameplay mutator offsets (kept 0x00000000ULL):
 *   RVA_FN_SPAWN_PED        : CREATE_PED 64-bit native hash unconfirmed for build 1.0.2.1.
 *   RVA_FN_SPAWN_ENTITY     : No (const char*, float, float, float) entity factory confirmed.
 *   RVA_PTR_PLAYER_COORDS   : Engine stores sector-packed vec4 at *(g_LocalPlayerPed+0x70), not a flat float[3] global.
 */
#define RVA_FN_SPAWN_PED           0x00000000ULL
#define RVA_FN_SPAWN_ENTITY        0x00000000ULL
#define RVA_PTR_PLAYER_COORDS      0x00000000ULL

#endif
