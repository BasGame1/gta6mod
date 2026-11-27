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
#define RVA_PTR_CLOCK_TIME         0x0AB5CDD0ULL
#define RVA_PTR_PLAYER_PED         0x0AB56E38ULL

/*
 * Internal helper RVAs confirmed by static analysis (not part of GameAPI; use via sdk/game.h hooks only):
 *   RVA_FN_GET_PLAYER_POS  : void f(undefined1(*out)[16]) — reads DAT_14ab56e38+0x70 (packed sector vec4),
 *                            then calls RVA_FN_DECODE_SECTOR_POS to unpack to world floats.
 *   RVA_PTR_PLAYER_PED     : longlong* — pointer to local player CPed object (0 when not in world).
 *   entity type 3 setter   : RVA 0x02EB0750 (thunk 0x02EB0740) — sets *(obj+0x30)=3, 9 bytes, no ABI for creation.
 *   g_StatsMgr             : RVA 0x0A922F98 — CStatsMgr singleton pointer.
 *
 * Unconfirmed gameplay mutator offsets: none of the candidates in game_scarlett_master.exe
 * match the GameAPI calling convention ((const char*,float,float,float) or (int64_t)).
 * CStatsMgr stat-add/set, CPed factory, and teleport are behind internal vtable dispatch;
 * direct call without full RTTI/runtime resolver is unsafe and left at 0x00000000ULL.
 */
#define RVA_FN_ADD_PLAYER_MONEY    0x00000000ULL
#define RVA_FN_TELEPORT_PLAYER     0x00000000ULL
#define RVA_FN_SPAWN_PED           0x00000000ULL
#define RVA_FN_SPAWN_ENTITY        0x00000000ULL
#define RVA_PTR_PLAYER_COORDS      0x00000000ULL

#endif
