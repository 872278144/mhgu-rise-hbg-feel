# Rise HBG Feel Mod (v1.1.2)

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
| Interact / Confirm (sheathed, native) | `B` | `pad_interact=B` |
| Crouch Fire enter/exit (drawn HBG) | `B` (native `Y+RT` also works; snaps facing to camera on entry) | `pad_crouch=B` |
| Sneak / Crouch (sheathed) | `L3` | `pad_sneak=L3` |
| Target Lock | `R3` | `pad_lock=R3` |
| Function Key (modifier) | `LB` | `pad_func=LB` |
| Run | `RB` (hold `RB` + `X/Y/B` for Hunter Arts) | `pad_run=RB` |
| Slow Walk | Native analog left-stick tilt | *(removed `pad_walk`)* |
| Ammo Up / Down | `FUNC + Y` / `FUNC + A` (`LB+Y` / `LB+A`) | `pad_ammo_up=FUNC+Y` / `pad_ammo_down=FUNC+A` |
| Item Bar Left / Right | `FUNC + X` / `FUNC + B` (`LB+X` / `LB+B`) | `pad_item_left=FUNC+X` / `pad_item_right=FUNC+B` |
| Hunter Art 1 / 2 / 3 | `RB + X` / `RB + Y` / `RB + B` | `pad_art1=RB+X` / `pad_art2=RB+Y` / `pad_art3=RB+B` |
| D-Pad | Native game camera control | *(unbound)* |

---

## Customizing Gamepad Bindings & In-Game Menu

Gamepad customization is stored in `engine_modules/riseaim/rise_aim.ini` (`[Gamepad]`), completely separate from KBM settings (`mhgurecomp.ini` is **never** modified):

1. **In-game menu (3 steps)**: Press `Insert` in-game — the floating **"Rise Aim - 手柄设置 (Rise HBG)"** window pops immediately to the front (non-overlapping and remembers its last window position). You can also open it inside Forge via: **Press `Insert` → click `Plugin UI` on the left → expand `Rise Aim - 崛起重弩手柄设置`**. Click any slot to capture a single button or 2-button combo (all actions except `功能键` support chords such as holding `LB`/`RB` + pressing `X/Y/A/B`), use `<` / `>` / `X`, or click **Reset Defaults**; changes save and apply immediately.
   > Note: Custom gamepad bindings activate **only when holding HBG in a quest** (`FIELD`, `weapon=4`). In town (`ctx=TOWN`, `weapon=-1`) native controls remain unchanged, which is normal.
2. **INI hot-reload**: Edit `[Gamepad]` in `<game>\engine_modules\riseaim\rise_aim.ini` (1–2 bindings separated by `|`). Changes hot-reload within ~0.2s. Valid key tokens: `A`, `B`, `X`, `Y`, `LB`, `RB`, `LT`, `RT`, `L3`, `R3`, `DPAD_UP`, `DPAD_DOWN`, `DPAD_LEFT`, `DPAD_RIGHT`, `FUNC` (modifier prefix e.g. `FUNC+Y`), `None` (aliases like `ZL/ZR/L1/R1/L2/R2/LStick/RStick` are also accepted).
3. **Conflict & error safety**: Conflicts are checked by physical key/chord: a chord (`LB+X`, `RB+X`) coexists legally with a bare key (`X`, `RB`), while two actions claiming the same bare key or same physical chord log `CONFLICT` and reject the change; invalid key names log `ERROR` and fall back safely without crashing.

---

## Features

1. **Aim-strafe without turning** — while holding aim, pressing `A` / `D` slides the hunter sideways while still facing the reticle.
2. **Instant snap to camera on aim** — pressing aim immediately aligns the hunter with the current camera direction.
3. **No reticle jump when stopping** — releasing movement while aim-strafing keeps the reticle steady.
4. **Directional dodge while aiming** — roll forward/left/back/right relative to the camera.
5. **No WASD camera drift during crouch fire (Valor HBG)** — mouse aiming stays independent.
6. **Crouch-fire ammo picker fixed** — scroll with wheel, confirm with `Left Mouse`, then fire immediately.
7. **Empty-mag shoot-button reload (KBM & Gamepad, including aiming)**.
8. **Wheel ammo switching / Ctrl+Wheel item bar (KBM)** + **LB+Y/A ammo, LB+X/B item bar, RB+X/Y/B Hunter Arts 1–3 (Gamepad)**.
9. **Quest-entry full magazines & per-ammo clip persistence**.
10. **Rise-style HBG gamepad customization & in-game menu (Xbox / Switch Pro)** — `L3` sneak, `B` drawn crouch fire / sheathed interact, `R3` target lock, `LB` function key, `RB` run + Hunter Arts, native stick-tilt slow walk; zero external drivers or background processes required.
11. **No more camera jump while aim-strafing** — analog stick dips below the game's ~49% threshold no longer drop out of aim, and every aimed action keeps the camera heading (no 90–115° snap when pushing the stick again).
12. **Right stick turns the view in crouch fire** — proportional to stick deflection (Valor crouch fire, LT aim, third person). Left stick / WASD still do not turn the view.
13. **Camera is free right after every shot** — the ~0.4–0.8 s post-shot camera lock is gone for mouse and right stick (including crouch fire). Recoil animation and strength are unchanged; the bullet still goes where the reticle was at the moment you fired.

---

## Installation

1. **Close the game** (`mhgurecomp.exe` must not be running).
2. Copy the `engine_modules` folder from this archive into the **game root** and merge/overwrite (or run `安装.bat`).
3. Ensure `<game>\engine_modules\enabled.txt` contains a line reading `riseaim`.
4. Launch the game. Confirm in `<game>\log.txt`:
   - `[riseaim] v1.1.2 ...`
   - `[engine modules] riseaim: loaded ...`

---

## Uninstallation

Close the game and delete `<game>\engine_modules\riseaim`. Nothing else is modified.
