# Mod menu

this mdk includes a builtin gta 5 style trainer menu with submenus, live telemetry status, and a console fallback for headless/HLE environments.

## Controls

| Action | Keyboard | Numpad |
| :--- | :--- | :--- |
| Toggle Menu | `F4` or `Insert` | — |
| Move Up | `Up Arrow` | `Numpad 8` |
| Move Down | `Down Arrow` | `Numpad 2` |
| Select / Enter Submenu | `Enter` | `Numpad 5` |
| Back / Close | `Backspace` | `Numpad 0` |

Console fallback: type `menu` in the MDK debug console (`src/script_vm.c`).

## Menu Structure

- **MAIN MENU**
  - `World & Time >`
    - `Set Time: Day (12:00)` (`g_exposed_api.day()`)
    - `Set Time: Night (00:00)` (`g_exposed_api.night()`)
  - `Player & Telemetry >`
    - `Read Player Pos` (`g_exposed_api.get_player_pos()`)
    - `Read Current FPS` (`g_exposed_api.get_fps()`)
    - `Add Cash (+$1000)` (`g_exposed_api.money(1000)`)
    - `Fire Death Event` (`events_fire(EVT_DEATH, ...)`)
  - `Spawner >`
    - `Spawn Ped Nearby` (`g_exposed_api.spawn_npc(...)`)
    - `Spawn Vehicle Nearby` (`g_exposed_api.spawn(...)`)
  - `Tools & Scripts >`
    - `Toggle Debug Console` (`debug_set_enabled(true)`)
    - `Reload Zip Mods` (`modzip_boot_packages()`)
    - `Texture Map Stats` (`texmap_stats()` — indexed & override counts)
    - `Print MDK Info` (`vm_exec_command("info")`)
  - `Close Menu`

## Dynamic loading

`src/menu.c` resolves `user32.dll` and `gdi32.dll` dynamically via `LoadLibraryA` + `GetProcAddress` (`init_ui_procs()`), with zero static `USER32`/`GDI32` PE imports in `gen/template_proxy.dll`
