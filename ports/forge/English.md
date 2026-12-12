# Rise Aim · Forge 0.1.0 preview 1

A controller-first preview for **Monster Hunter Generations Ultimate 1.4.0**. The Android and emulator packages use different plugins with the same file name. Install exactly one. Back up your save and test offline. **No in-game or device testing has been completed.** The stable Windows MHGURecomp release is [v1.1.7](https://github.com/872278144/mhgu-rise-hbg-feel/releases/tag/v1.1.7).

## Android

Use the **Android** ZIP in the [official MHGURecomp APK](https://github.com/morerokk/MHGURecomp/blob/0.22.2/README.md#android). Open settings with Plus + Minus, select **Android → Import mod (zip)**, then close and relaunch the app. Check that RiseAim is enabled in Mods. Select **Mods → Open the Forge menu** and expand **Rise Aim Android 0.1.0**. Forge support is built in. A manual install places `RiseAim/romfs/nativeNX/plugins/riseaim.nro` under the active `mods` folder.

## PC Switch emulators

Use the **PC-Emulators** ZIP. Install the full [Forge 2.0.0 distribution](https://github.com/Fexty12573/forge/releases/tag/v2.0.0) separately. Place `forge` and `RiseAim` side by side inside the game's mods directory. Keep existing loader files intact. Avoid duplicate loaders and conflicting input mods.

- **Ryujinx** provides **Open Mods Directory** on the game's context menu. Follow [Forge's Ryujinx instructions](https://github.com/Fexty12573/forge/tree/v2.0.0#installing-ryujinx) for per-game PPTC, caches and direct keyboard access. Restart. The supplied Forge configuration uses Insert to open the menu.
- **Eden / Yuzu** support is experimental. Open **Open Mod Data Location**, check both entries and the 1.4.0 update under **Add-Ons**, then restart. Builds differ in support for the Forge loader. A listed mod does not prove the plugin loaded.
- Verify **Rise Aim Emulator 0.1.0 → Ready**. If Forge cannot run, restore your original setup. The optional offline `PC-Controller.html` makes a new INI or JSON input profile from an existing standalone controller profile. It only swaps buttons, affects menus too and should be used with Rise Aim disabled.

## Testing and removal

With a heavy bowgun equipped, hold ZL to aim. Push the left stick left/right, return it to center, then roll with B. Try a moving shot. ZR fires, draws when sheathed or requests a reload when empty. Release ZR after drawing or reloading. X reloads, Y sheathes, R runs, A interacts when sheathed or requests siege when drawn. The game still decides whether an action is allowed. Start with default input settings.

Check the session indicators **HBG detected**, **Aim**, **Aim walk**, **Lateral input**, **Root motion** and **Animation**. Some movements use only one of the last two paths. Toggle **Rise controls** and **Aim strafe** independently to isolate problems. Settings reset on restart. There is no native desktop mouse integration, custom touch overlay or full Windows configuration support.

To remove, disable RiseAim and restart, or move its folder outside the mods directory with the game closed. Keep Forge if other mods need it. To compare FPS, keep the scene and settings fixed and test for 30 seconds each while idle, aiming and strafing, with and without the plugin. Please [report](https://github.com/872278144/mhgu-rise-hbg-feel/issues) platform versions, settings, session indicators and reproduction steps without sharing game files, saves, credentials, device IDs or personal paths.

The tests use synthetic controller and player data. They cover ARM execution of both plugins, the original 0.22.1 and 0.22.2 mod directory scanner, loader and interpreter with stub services, static checks against both APKs, and the public exports of Forge 2.0.0. Real input latency, performance, camera behavior and emulator loader compatibility still need verification.
