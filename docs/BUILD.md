# 崛起重弩手感mod · Rise HBG Feel — 构建说明

本模块是 **MHGURecomp（PC 移植版）引擎模块**，产物是一个 `riseaim.dll`，
放进 `<游戏目录>/engine_modules/riseaim/` 并在 `enabled.txt` 里加一行 `riseaim` 即可加载。

## 环境

- Windows x64
- MSYS2（UCRT64 工具链）：`C:\msys64\ucrt64\bin\clang.exe`
- 目标版本：MHGURecomp **0.20.3**（模块 API `api=1`）

## 编译

在 `src/` 目录下：

```bash
clang -O2 -Wall -Wextra -shared -o riseaim.dll   riseaim.c adapter.c aim_strafe.c mousecam.c reload_wheel.c   act_hook.c leftdraw_fast.c keymap.c
```

不需要链接额外的 DLL（会引入 libatomic 依赖，导致模块静默加载失败）。

## 部署

```
<游戏目录>/engine_modules/riseaim/riseaim.dll
<游戏目录>/engine_modules/riseaim/rise_aim.ini
<游戏目录>/engine_modules/enabled.txt   ← 单独一行 riseaim
```

启动后看 `<游戏目录>/log.txt`：

```
[riseaim] v1.0.2 · api=1 · port=0.20.3
[engine modules] riseaim: loaded
```

## 配置

`rise_aim.ini` 里可开关各功能（`aim_strafe`、`aim_snap_cap`、`AimFOV`、
`crouch_no_wasd_cam`、`siege_select_fix`、`ammo_persist` 等），键位一律从
`mhgurecomp.ini` 的 `[Actions.Kbm.Weapon.HBG]` 热读，不硬编码。

## 免责

非官方 mod，与 Capcom / Nintendo 无关，不含任何游戏本体资源。
