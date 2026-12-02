#include "modloader.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool vm_is_script_ext(const char *path) {
    if (!path) return false;
    const char *dot = strrchr(path, '.');
    if (!dot) return false;
    static const char *const exts[] = {".script", ".scripts", ".gtavi", ".gtascript"};
    for (size_t i = 0; i < sizeof(exts) / sizeof(exts[0]); ++i) {
        if (_stricmp(dot, exts[i]) == 0) return true;
    }
    return false;
}

bool vm_exec_command(const char *line) {
    char cmd[64] = {0};
    char arg1[256] = {0};
    float x = 0.0f, y = 0.0f, z = 0.0f;
    long long amount = 0;

    while (*line == ' ' || *line == '\t') line++;
    if (*line == '\0' || *line == '#' || *line == ';') return true;

    if (sscanf(line, "%63s", cmd) != 1) return false;

    if (strcmp(cmd, "day") == 0) {
        return g_exposed_api.day();
    } else if (strcmp(cmd, "night") == 0) {
        return g_exposed_api.night();
    } else if (strcmp(cmd, "money") == 0 && sscanf(line, "%*s %lld", &amount) == 1) {
        return g_exposed_api.money((int64_t)amount);
    } else if (strcmp(cmd, "tp") == 0 && sscanf(line, "%*s %f %f %f", &x, &y, &z) == 3) {
        return g_exposed_api.tp(x, y, z);
    } else if (strcmp(cmd, "spawn_npc") == 0 && sscanf(line, "%*s %255s %f %f %f", arg1, &x, &y, &z) == 4) {
        return g_exposed_api.spawn_npc(arg1, x, y, z) != 0;
    } else if (strcmp(cmd, "spawn") == 0 && sscanf(line, "%*s %255s %f %f %f", arg1, &x, &y, &z) == 4) {
        return g_exposed_api.spawn(arg1, x, y, z) != 0;
    } else if (strcmp(cmd, "load_assets") == 0 && sscanf(line, "%*s %255s", arg1) == 1) {
        return g_exposed_api.load_assets(arg1);
    } else if (strcmp(cmd, "death") == 0) {
        events_fire(EVT_DEATH, 0, "console_trigger");
        return true;
    } else if (strcmp(cmd, "script") == 0 && sscanf(line, "%*s %255s", arg1) == 1) {
        return vm_run_script_file(arg1, true);
    } else if (strcmp(cmd, "pos") == 0) {
        g_exposed_api.get_player_pos(&x, &y, &z);
        printf("[Debug] Player Pos: X=%.2f Y=%.2f Z=%.2f\n", x, y, z);
        return true;
    } else if (strcmp(cmd, "fps") == 0) {
        printf("[Debug] Current FPS: %.1f\n", g_exposed_api.get_fps());
        return true;
    } else if (strcmp(cmd, "echo") == 0 || strcmp(cmd, "print") == 0 || strcmp(cmd, "log") == 0 || strcmp(cmd, "say") == 0) {
        const char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        while (*p && *p != ' ' && *p != '\t') p++;
        while (*p == ' ' || *p == '\t') p++;
        printf("%s\n", p);
        fflush(stdout);
        g_exposed_api.log(p);
        return true;
    } else if (strcmp(cmd, "tex_find") == 0 && sscanf(line, "%*s %255s", arg1) == 1) {
        char found[MAX_PATH] = {0};
        uint32_t entry = 0;
        if (texmap_find(arg1, found, sizeof(found), &entry)) {
            printf("[TexMap] %s -> %s (entry=%u)\n", arg1, found, entry);
        } else {
            printf("[TexMap] Not found: %s\n", arg1);
        }
        return true;
    } else if (strcmp(cmd, "tex_map") == 0) {
        char arg2[256] = {0};
        if (sscanf(line, "%*s %255s %255s", arg1, arg2) == 2) {
            return texmap_override(arg1, arg2);
        }
        return false;
    } else if (strcmp(cmd, "stat_set") == 0) {
        if (sscanf(line, "%*s %255s %lld", arg1, &amount) == 2) {
            return g_exposed_api.stat_set(arg1, (int32_t)amount);
        }
        return false;
    } else if (strcmp(cmd, "stat_add") == 0) {
        if (sscanf(line, "%*s %255s %lld", arg1, &amount) == 2) {
            return g_exposed_api.stat_add(arg1, (int32_t)amount);
        }
        return false;
    } else if (strcmp(cmd, "menu") == 0) {
        menu_toggle();
        return true;
    } else if (strcmp(cmd, "native_dump") == 0) {
        const char *outp = (sscanf(line, "%*s %255s", arg1) == 1) ? arg1 : NULL;
        uint32_t n = hook_dump_natives(outp);
        printf("[NativeDump] Dumped %u native wrappers.\n", n);
        return n > 0;
    } else if (strcmp(cmd, "native_call") == 0) {
        unsigned long long rva = 0, a0 = 0, a1 = 0;
        int parsed = sscanf(line, "%*s %llx %llx %llx", &rva, &a0, &a1);
        if (parsed >= 1) {
            uint64_t ret = 0;
            bool ok = hook_call_native((uintptr_t)rva, (uint64_t)a0, (uint64_t)a1, &ret);
            printf("[NativeCall] rva=0x%llX ok=%d ret=0x%llX\n", rva, ok ? 1 : 0, (unsigned long long)ret);
            return ok;
        }
        return false;
    } else if (strcmp(cmd, "help") == 0) {
        printf("Commands: menu | native_dump [path] | native_call <0xRVA> [a0] [a1] | stat_set <name|0xhash> <val> | stat_add <name|0xhash> <delta> | tex_find <name|0xhash> | tex_map <name|0xhash> <path> | day | night | money <delta> | tp <x> <y> <z> | "
               "spawn_npc <id> <x> <y> <z> | spawn <id> <x> <y> <z> | "
               "load_assets <path> | death | script <path> | echo <text> | pos | fps | logo | info\n");
        return true;
    } else if (strcmp(cmd, "logo") == 0) {
        logo();
        return true;
    } else if (strcmp(cmd, "info") == 0) {
        logo();
        printf("MDK - MODS DEVELOPMENT KIT\n");
        printf("Version: %d\n", VERSION);
        return true;
    }

    printf("[ScriptVM] Unknown or malformed command: %s\n", line);
    return false;
}

bool vm_run_script_file(const char *script_path, bool allowed) {
    if (!allowed) {
        g_exposed_api.log("[Security] Blocked script() call because SCRIPTS is false.");
        return false;
    }
    FILE *fp = fopen(script_path, "r");
    if (!fp) {
        g_exposed_api.log("[ScriptVM] Failed to open script file.");
        return false;
    }

    char line[512];
    while (fgets(line, sizeof(line), fp)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == '\n')) {
            line[--len] = '\0';
        }
        vm_exec_command(line);
    }
    fclose(fp);
    return true;
}
