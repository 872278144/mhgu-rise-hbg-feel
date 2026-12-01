# Rise HBG Feel Mod (v1.1.0)

Gives keyboard + mouse and gamepad Heavy Bowgun (HBG) controls in **MHGURecomp 0.20.3** a feel close to *Monster Hunter Rise*, with a built-in in-game gamepad keybind settings page.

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

### 2. Gamepad Defaults (Rise HBG layout · Xbox / Switch Pro)
| Action | Default | INI Key (`rise_aim.ini` `[Gamepad]`) |
|---|---|---|
| Aim | `LT` | `pad_aim=LT` |
| Shoot (draw when sheathed / auto-reload on empty) | `RT` | `pad_shoot=RT` |
| Sheathe | `X` | `pad_sheathe=X` |
| Reload | `Y` | `pad_reload=Y` |
| Dodge | `A` | `pad_dodge=A` |
| Interact / Confirm | `B` | `pad_interact=B` |
| Run | `RB` or `L3` | `pad_run=RB|L3` |
| Slow Walk | `LB` | `pad_walk=LB` |
| Ammo Up / Down | `DPAD_UP` / `DPAD_DOWN` | `pad_ammo_up` / `pad_ammo_down` |
| Item Bar Left / Right | `DPAD_LEFT` / `DPAD_RIGHT` | `pad_item_left` / `pad_item_right` |

---

## Customizing Gamepad Bindings & In-Game Menu

Gamepad customization is stored in `engine_modules/riseaim/rise_aim.ini` (`[Gamepad]`), completely separate from KBM settings (`mhgurecomp.ini` is **never** modified):

1. **In-game menu**: Press `Insert` (or `F1` / `Start + Back` → `Mods` → `Open the Forge menu`) to open **"Rise Aim - 手柄设置 (Rise HBG)"**. Click any binding button and press a gamepad button to capture (or use `<` / `>` / `X`), or click **Reset Defaults**; changes save and apply immediately.
2. **INI hot-reload**: Edit `[Gamepad]` in `<game>\engine_modules\riseaim\rise_aim.ini` (1–2 keys separated by `|`). Changes hot-reload within ~0.2s. Valid key tokens: `A`, `B`, `X`, `Y`, `LB`, `RB`, `LT`, `RT`, `L3`, `R3`, `DPAD_UP`, `DPAD_DOWN`, `DPAD_LEFT`, `DPAD_RIGHT`, `None` (aliases like `ZL/ZR/L1/R1/L2/R2/LStick/RStick` are also accepted).
3. **Conflict & error safety**: Binding the same gamepad key to two actions logs `CONFLICT` and rejects the conflicting config instead of silently dropping a binding; invalid key names log `ERROR` and fall back safely without crashing.

---

## Features

1. **Aim-strafe without turning** — while holding aim, pressing `A` / `D` slides the hunter sideways while still facing the reticle.
2. **Instant snap to camera on aim** — pressing aim immediately aligns the hunter with the current camera direction.
3. **No reticle jump when stopping** — releasing movement while aim-strafing keeps the reticle steady.
4. **Directional dodge while aiming** — roll forward/left/back/right relative to the camera.
5. **No WASD camera drift during crouch fire (Valor HBG)** — mouse aiming stays independent.
6. **Crouch-fire ammo picker fixed** — scroll with wheel, confirm with `Left Mouse`, then fire immediately.
7. **Empty-mag shoot-button reload (KBM & Gamepad, including aiming)**.
8. **Wheel ammo switching / Ctrl+Wheel item bar (KBM)** + **D-Pad Up/Down ammo & Left/Right item bar (Gamepad)**.
9. **Quest-entry full magazines & per-ammo clip persistence**.
10. **Rise-style HBG gamepad customization & in-game menu (Xbox / Switch Pro)** — zero external drivers or background processes required.

---

## Installation

1. **Close the game** (`mhgurecomp.exe` must not be running).
2. Copy the `engine_modules` folder from this archive into the **game root** and merge/overwrite (or run `安装.bat`).
3. Ensure `<game>\engine_modules\enabled.txt` contains a line reading `riseaim`.
4. Launch the game. Confirm in `<game>\log.txt`:
   - `[riseaim] v1.1.0 ...`
   - `[engine modules] riseaim: loaded ...`

---

## Uninstallation

Close the game and delete `<game>\engine_modules\riseaim`. Nothing else is modified.
