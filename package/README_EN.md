# Rise HBG Feel · 崛起重弩手感mod (v1.0.2)

Gives keyboard + mouse Heavy Bowgun (HBG) controls in **MHGURecomp 0.20.3** a feel close to *Monster Hunter Rise*.

---

## Default key bindings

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

> The mod reads your HBG bindings from `mhgurecomp.ini` in the game root at load time. If you rebind keys in-game, the mod follows — no separate config needed.

---

## Compatibility

- Built for **MHGURecomp** (the PC port of Monster Hunter Generations Ultimate) **0.20.3**, module API `api=1`.
- **No other version is tested**: the Switch original, Yuzu / Ryujinx, other ports, or any non-0.20.3 build are
  unsupported. The mod hooks engine-module APIs and hard-coded addresses matched to 0.20.3; a different build
  needs re-mapping.
- Full source (`src/`) and build notes (`docs/BUILD.md`) are included, so you can port it yourself — porting is
  mostly re-locating the address table and re-running the regression checks.

## Features

1. **Aim-strafe without turning** — while holding `Right Mouse`, pressing `A` / `D` slides the hunter sideways while still facing the reticle; no more turning in place.
2. **Instant snap to camera on aim** — pressing `Right Mouse` immediately aligns the hunter with the current camera direction.
3. **No reticle jump when stopping** — releasing `WASD` while aim-strafing keeps the reticle steady (no rebound or snap).
4. **Directional dodge while aiming** — hold `Right Mouse` and press `W`/`A`/`S`/`D` + `Space` to roll forward/left/back/right relative to the camera.
5. **No WASD camera drift during crouch fire (Valor HBG)** — inside crouch-fire, `WASD` no longer drags the camera; mouse aiming stays fully independent.
6. **Crouch-fire ammo picker fixed** — scroll with the wheel, confirm with `Left Mouse`, then fire immediately.
7. **Empty-mag left click reloads** — pressing `Left Mouse` on an empty magazine starts a reload right away, including while aiming.
8. **Wheel ammo switching / Ctrl+Wheel item bar** — one wheel notch = one ammo step (works while aiming); `Ctrl + Wheel` cycles the item bar.
9. **Quest-entry full magazines & per-ammo clip persistence** — every carried fireable ammo type starts full on quest entry (0-count stays 0, clamped to clip cap and pouch), and wheel switching preserves each ammo's remaining clip count (reloading still deducts from the pouch).

---

## Installation

1. **Close the game** (`mhgurecomp.exe` must not be running).
2. Copy the `engine_modules` folder from this archive into the **game root** and merge/overwrite
   (e.g. `E:\MHGU-PC\Windows-MHGURecomp\`, so that `riseaim.dll` and `rise_aim.ini` end up in
   `<game>\engine_modules\riseaim\`).
3. Check `<game>\engine_modules\enabled.txt`:
   - it must contain a line reading `riseaim`;
   - if the file does not exist, create it with that single line; if other modules are listed, add
     `riseaim` on its own line — do not overwrite the existing entries.
4. Launch the game. Confirm in `<game>\log.txt`:
   - `[riseaim] v1.0.2 ...`
   - `[engine modules] riseaim: loaded ...`

---

## Uninstallation

Close the game and delete `<game>\engine_modules\riseaim`. Nothing else is modified.

---

## Known limitations

- **Heavy Bowgun only** — the mod stays idle for other weapon types.
- **No game files are modified** — no executables or resource packs are patched.
- **`mhgurecomp.ini` is never edited** by install, runtime or uninstall.
- Built against the `MHGURecomp 0.20.3` module API; other builds are untested.

---

## FAQ

**Q: Installed but nothing happens?**
Check that 1) `<game>\engine_modules\riseaim\` contains both `riseaim.dll` and `rise_aim.ini`;
2) `enabled.txt` lists `riseaim` on its own line; 3) `rise_aim.ini` has `Enabled=1` and `ProbeOnly=0`;
4) `log.txt` shows `[riseaim] v1.0.2` and `[engine modules] riseaim: loaded`.

**Q: Does it conflict with Forge / romfs mods such as `GUWheelCursor`?**
No. The mod loads through the engine module directory and does not touch Forge mod files, so it can
coexist with them.

**Q: Can I disable it without deleting files?**
Set `Enabled=0` in `<game>\engine_modules\riseaim\rise_aim.ini` and restart the game.

**Q: I rebound my keys in-game — does the mod follow?**
Yes. It reads the HBG bindings from `mhgurecomp.ini` (fire, reload, aim, run, dodge, …) at load time.
