# Rise HBG Feel Mod (v1.1.8)

Keyboard, mouse and gamepad controls for Heavy Bowgun in **MHGURecomp 0.20.3 through 0.23.4 on Windows x64**. One DLL covers Xbox, Switch Pro and PS4 layouts, in-game bindings and three sensitivity settings.

## Changes and test coverage

- **Eliminated severe Windows kernel CPU & FPS drop overhead**: Cached committed guest memory ranges (8 slots, 500 ms TTL) across `leftdraw_fast.c` and `aim_strafe.c` to stop contending with MHGURecomp's `MEM_WRITE_WATCH` / `GetWriteWatch` kernel lock; replaced hot-path `GetAsyncKeyState` calls with lock-free SDL shadow state; removed steady-state exclusive lock contention, redundant ownership formatting, and per-call `GetForegroundWindow` queries. Real-game benchmarks on `MHGURecomp 0.22.2` and `0.23.4` (240 FPS cap, active HBG aimed strafing + shooting) dropped kernel CPU from 5.5–6.6× vanilla back down to vanilla baseline (`239.8–239.9 fps`).
- **MHGURecomp 0.22.3 through 0.23.4 support**: Fixed `igSliderFloat` cimgui thunk extraction on `0.23.4` (`38/38` menu symbols resolved). Verified 26 upstream Windows packages (`0.20.3`–`0.23.4`) plus simulated host and unit tests.
- New versions are detected at startup. The module checks input definitions and host interfaces. Unknown versions must resolve all 24 core signatures uniquely before guest-dependent features can run. Incompatible changes may require an update. The module does not download code.

## Installation and upgrades

1. Close the game and back up the existing `engine_modules\riseaim` folder.
2. Extract the release zip. Place the folder containing `安装.bat` next to `mhgurecomp.exe` and run that batch file. It preserves your current INI and other enabled modules.
3. For manual upgrades replace only `engine_modules\riseaim\riseaim.dll`. For a fresh manual install also copy `rise_aim.ini` and add a separate `riseaim` line to `engine_modules\enabled.txt`.
4. Check `log.txt` for `[riseaim] v1.1.8`, `[engine modules] riseaim: loaded` and `[riseaim/strafe] installed aim_strafe=1`.

## Checking aim and frame rate

In an offline quest, hold right mouse and alternate A/D, or hold LT and move the left stick sideways. Check the reticle while starting, reversing and stopping. Compare standing, aiming and lateral movement for 30 seconds each with identical settings. Repeat after setting `Enabled=0` and restarting. Then re-enable the module.

Keep `CameraDiagnostics=0` and both trace settings off during comparisons. If strafing fails, check `Enabled=1`, `ProbeOnly=0`, `aim_strafe=1` and remove any version override. Reproduce the issue, then use Insert → Export Diag. Under `[Aimed movement]` in `riseaim_diag.txt`, look for `guest_state=1 aim_strafe_active=1 camera_counters=1`. The next line records whether the module saw aiming, aimed walking, a sideways movement basis and either motion path since launch. Share just those two lines, the port version, input device and frame rate comparison. Keep full logs and paths private.

---

## Default Key Bindings

### 1. Keyboard & Mouse (follows `mhgurecomp.ini`)
- `WASD` — move
- `Left Mouse` — fire / draw weapon when sheathed
- `Right Mouse` (hold) — aim
- `R` — draw / reload
- `E` — sheathe
- `Space` — dodge roll
- `Left Shift` — run
- `C` — crouch
- `Wheel` — cycle ammo
- `Ctrl + Wheel` — cycle item bar

> KBM bindings automatically follow `[Actions.Kbm.Weapon.HBG]` in `mhgurecomp.ini`.

### 2. Gamepad Defaults (Rise HBG layout · Xbox / Switch Pro / PS4)
| Action | Xbox | Switch Pro | PS4 | INI Key (`rise_aim.ini` `[Gamepad]`) |
|---|---|---|---|---|
| Aim | `LT` | `ZL` | `L2` | `pad_aim=LT` |
| Shoot (draw / empty-mag reload) | `RT` | `ZR` | `R2` | `pad_shoot=RT` |
| Sheathe | `X` | `Y` | `□` | `pad_sheathe=X` |
| Reload | `Y` | `X` | `△` | `pad_reload=Y` |
| Dodge | `A` | `B` | `✕` | `pad_dodge=A` |
| Interact / Confirm (sheathed, native) | `B` | `A` | `○` | `pad_interact=B` |
| Crouch Fire enter/exit (drawn HBG; auto-passthrough during Siege Ammo Select) | `B` | `A` | `○` | `pad_crouch=B` |
| Sneak / Crouch (sheathed) | `L3` | `L3` | `L3` | `pad_sneak=L3` |
| Target Lock | `R3` | `R3` | `R3` | `pad_lock=R3` |
| Function Key (modifier / short-tap camera reset) | `LB` (tap `≤180ms` = native L camera/lock-on reset; hold = modifier) | `L` | `L1` | `pad_func=LB` / `pad_func_tap_ms=180` |
| Run | `RB` | `R` | `R1` | `pad_run=RB` |
| Slow Walk | Left-stick tilt | Left-stick tilt | Left-stick tilt | *(removed `pad_walk`)* |
| Ammo Up / Down | `LB+Y` / `LB+A` | `L+X` / `L+B` | `L1+△` / `L1+✕` | `pad_ammo_up=FUNC+Y` / `pad_ammo_down=FUNC+A` |
| Item Bar Left / Right | `LB+X` / `LB+B` | `L+Y` / `L+A` | `L1+□` / `L1+○` | `pad_item_left=FUNC+X` / `pad_item_right=FUNC+B` |
| Hunter Art 1 / 2 / 3 (`art_delivery=native`) | `RB+X` / `RB+Y` / `RB+B` | `R+Y` / `R+X` / `R+A` | `R1+□` / `R1+△` / `R1+○` | `pad_art1=RB+X` / `pad_art2=RB+Y` / `pad_art3=RB+B` |
| Menu (native) | `View/Menu` | `−/+` | `Share/Options` | *(native kept)* |
| D-Pad / Chat | Native | Native | Native | `pad_chat=None` |
| **Controller Layout Mode** | Auto-detect (SDL3 + VID) or manual override | `pad_layout=auto` / `xbox` / `switch` / `ps4` | Bindings stay positional & untouched | `pad_layout=auto` |
| **3-Tier Right-Stick Sensitivity** | In-menu sliders & `<` `>` (`0.50~2.00`, step `0.05`) | Gamepad only | KBM mouse untouched | `pad_cam_sens=1.00` / `pad_aim_sens=1.00` / `pad_crouch_sens=1.00` |

> **Controller Auto-Detection & Manual Override (`v1.1.5`)**: Bindings are stored by SDL3 physical position — switching controllers or layouts **never alters or resets your bindings**. SDL3 detects Xbox (`045E`), Switch Pro / Joy-Con (`057E`), and PS3/PS4/PS5 (`054C`) automatically including hot-swap. If you use **BetterJoy** or **DS4Windows** (which emulate a virtual Xbox controller), simply pick **Switch Pro** or **PS4** in the in-game menu (`手柄类型 [自动▾]`) or set `pad_layout=switch` / `pad_layout=ps4` in `rise_aim.ini`.

---

## Control Type 1/2/3 Takeover, Native Hunter Arts & CraftWheel Coexistence

1. **Consistent Rise feel across Control Types 1 / 2 / 3 (`RB` runs only, never aims)**: Inside a quest while holding HBG (`ctx=FIELD`, `weapon=4`), the mod takes over all 14 Rise HBG controls above and swallows native double-triggers regardless of MHGU Options Page 3 **Control Type (Type 1 / Type 2 / Type 3)** or reset port settings (`SplitDashWeaponR=0`). Native `R` aim is stripped (`native_R=stripped`) whenever `pad_aim` is not bound to `RB` (or `RT` under `dash_zr=1`), while rebinding `pad_aim=RB` still aims normally. The mod **never modifies** your in-game options.
2. **Native Hunter Art delivery (`art_delivery=native`)**: Hunter Arts 1/2/3 work out-of-the-box with stock `HunterArtKeys=0` across all Control Types and bindings (`RB+X/Y/B` or `LB+X/Y/B`) via collision-free `FN_ART_HOOK` + `FN_ART_READY`. Cooldown and busy states (e.g. rolling) never misfire or consume gauge; unequipped new characters show a clear menu/log hint (*note*: MHGU Hunter Art slots depend on Hunter Style: Striker/Alchemy = 3, Guild = 2, Aerial/Adept/Valor = 1).
3. **Siege Ammo Selection confirm fixed**: During Siege Ammo Selection (`STATE_SIEGE_AMMO_SELECT`), physical `B` passes straight through to confirm ammo even when `pad_crouch=B` or `pad_crouch=Y+B`.
4. **GU-CraftWheel coexistence**: Default `RB+X/Y/B` Hunter Arts never collide with `LB`-held CraftWheel; quick `LB+X/Y/A/B` taps switch items/ammo without popping the wheel, and binding Hunter Arts onto `LB+*`/`FUNC+*` shows a yellow recommendation in the menu.
5. **Zero interference outside quests, during chat, or overlays**: Outside quests (`TOWN` / `MENU`), during chat/text input, or while `F1` Settings / `Insert` Forge overlay is open (`suppress=1 overlay=1`), **`taken=0`** — closing the overlay automatically restores `taken=14`.

---

## Customizing Gamepad Bindings, 3-Tier Sensitivity, Recovery & Diagnostics

Gamepad customization is stored in `engine_modules/riseaim/rise_aim.ini` (`[Gamepad]`, `ini_version=5`), completely separate from KBM settings (`mhgurecomp.ini` is **never** modified):

1. **In-game menu (3 steps)**: Press `Insert` in-game — the floating **"Rise Aim - 手柄设置 (Rise HBG)"** window pops immediately to the front (non-overlapping and remembers its last window position). You can also open it inside Forge via: **Press `Insert` → click `Plugin UI` on the left → expand `Rise Aim - 崛起重弩手柄设置`**. Use the top **Controller Type (`手柄类型`)** selector to stay on **Auto** or lock **Xbox / Switch Pro / PS4** manually, or click **重新识别** to re-scan SDL3 controllers.
2. **3-Tier Gamepad Right-Stick Sensitivity**: Adjust **Camera (`pad_cam_sens`)**, **Aim (`pad_aim_sens`)**, and **Crouch Fire (`pad_crouch_sens`)** (`0.50~2.00`, step `0.05`) directly with `<` / slider / `>` in the menu. Priority is **CROUCH > AIM > CAM**, changes take effect immediately, **KBM mouse sensitivity is never affected**, and the footer displays the live active tier & multiplier.
3. **One-click Recovery & Diagnostics**:
   - **恢复崛起默认 / Reset**: Rewrites `rise_aim.ini` to clean `v1.1.5` Rise defaults (including `pad_layout=auto` and `1.00` sensitivities) immediately.
   - **清除本地配置 / Clear INI**: Deletes `rise_aim.ini` and resets in-memory bindings; the next launch auto-generates a fresh default `rise_aim.ini`.
   - **导出诊断 / Export Diag**: Writes `engine_modules/riseaim/riseaim_diag.txt` with mod version, host port version, controller detection/layout info, 24 resolved guest addresses, mousecam binding, live Page 3 game options, sensitivity, Hunter Art delivery/equipped status, gate/overlay suppression stats, and active/raw INI.
   - **Safe Upgrade (`ini_version=5`)**: Upgrading from `v1.1.3`/`v1.1.4` (`ini_version=3` or `4`) **preserves all custom keybinds & sensitivities** and adds `pad_layout=auto` automatically; older `v1.1.0`/`v1.1.1` configs auto-migrate to `v1.1.5` defaults.
3. **INI hot-reload**: Edit `[Gamepad]` in `<game>\engine_modules\riseaim\rise_aim.ini` (1–2 bindings separated by `|`). Changes hot-reload within ~0.2s. Valid key tokens: `A`, `B`, `X`, `Y`, `LB`, `RB`, `LT`, `RT`, `L3`, `R3`, `DPAD_UP`, `DPAD_DOWN`, `DPAD_LEFT`, `DPAD_RIGHT`, `FUNC` (modifier prefix e.g. `FUNC+Y`), `None` (aliases like `ZL/ZR/L1/R1/L2/R2/LStick/RStick` are also accepted).
4. **Conflict & error safety**: Conflicts are checked by physical key/chord: a chord (`LB+X`, `RB+X`) coexists legally with a bare key (`X`, `RB`), while two actions claiming the same bare key or same physical chord log `CONFLICT` and reject the change; invalid key names log `ERROR` and fall back safely without crashing.

---

## Features

1. **Aim-strafe without turning** — while holding aim, pressing `A` / `D` slides the hunter sideways while still facing the reticle.
2. **Instant snap to camera on aim** — pressing aim immediately aligns the hunter with the current camera direction.
3. **No reticle jump when stopping** — releasing movement while aim-strafing keeps the reticle steady.
4. **Directional dodge while aiming** — roll forward/left/back/right relative to the camera.
5. **No WASD camera drift during crouch fire (Valor HBG)** — mouse aiming stays independent.
6. **Crouch-fire ammo picker fixed** — scroll with wheel, confirm with `Left Mouse`, then fire immediately.
7. **Empty-mag shoot-button reload (KBM & Gamepad, including aiming)**.
8. **Wheel ammo switching / Ctrl+Wheel item bar (KBM)** + **LB+Y/A ammo, LB+X/B item bar, RB+X/Y/B Hunter Arts 1–3 (Gamepad)** — every ammo/item switch triggers the game's native 5-slot preview bubble (~550ms, HUD-scoped so immediate firing is never blocked) and plays the native UI switch sound effect (`FN_UI_SE`).
9. **Quest-entry full magazines & per-ammo clip persistence**.
10. **Rise-style HBG gamepad customization & in-game menu (Xbox / Switch Pro / PS4)** — `L3` sneak, `B` drawn crouch fire / sheathed interact, `R3` target lock, `LB` short-tap native camera/lock-on reset (`pad_func_tap_ms=180`, set `0` to disable) + hold function key, `RB` run + Hunter Arts, native stick-tilt slow walk; zero external drivers or background processes required.
11. **No more camera jump while aim-strafing** — analog stick dips below the game's ~49% threshold no longer drop out of aim, and every aimed action keeps the camera heading (no 90–115° snap when pushing the stick again).
12. **Right stick turns the view in crouch fire** — proportional to stick deflection (Valor crouch fire, LT aim, third person). Left stick / WASD still do not turn the view.
13. **Camera is free right after every shot** — the ~0.4–0.8 s post-shot camera lock is gone for mouse and right stick (including crouch fire). Recoil animation and strength are unchanged; the bullet still goes where the reticle was at the moment you fired.
14. **Multi-version support** — see the compatibility checks above.
15. **Control Type 1/2/3 takeover + strict quest/chat gating + recovery tools** — unified Rise HBG controls across all in-game Control Types without double-triggers, `taken=0` in town/hub/menus/chat, automatic `ini_version=3` migration, and in-menu `Reset` / `Clear INI` / `Export Diag`.

---

## Uninstallation

Close the game and delete `<game>\engine_modules\riseaim`. Remove the line for this module from `engine_modules\enabled.txt`. Keep the entries for other modules.
