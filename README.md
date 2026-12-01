# 崛起重弩手感 mod · Rise HBG Feel

Monster Hunter Generations Ultimate 的 PC 移植版 **MHGURecomp 0.20.3** 上的重弩键鼠手感增强 mod，
把《怪物猎人：崛起》的瞄准与射击手感搬进来。

> 本 mod 仅因本人爱玩重弩而用 AI 制作，本人不懂代码。

> 非官方 mod，与 Capcom / Nintendo 无关；不含任何游戏本体资源，只提供引擎模块（DLL）与配置。

## 功能

1. 瞄准左右平移不转身（面向准星横移）
2. 一按瞄准立刻转向视角方向
3. 瞄准中停下不瞬移
4. 瞄准中 W/A/S/D + 空格 = 前/后/左/右翻滚
5. 蹲射（勇气重弩）中 WASD 不再转动镜头
6. 蹲射选弹：滚轮翻动、左键确认、确认后直接开火
7. 空弹左键直接装填（含瞄准态）
8. 滚轮切弹药 / Ctrl+滚轮切道具栏
9. 任务开始所有弹种满装填；滚轮切弹保留各弹种弹夹状态

键位与游戏内 `mhgurecomp.ini` 同步（改键后无需改本 mod）。

## 安装

1. 关闭游戏
2. **把 zip 直接解压到游戏根目录**（`mhgurecomp.exe` 所在的那一层），双击 `安装.bat`
3. 脚本会自动把 `engine_modules/riseaim` 放好，并在 `engine_modules/enabled.txt` 里补一行 `riseaim`
4. 启动游戏，`log.txt` 出现 `[riseaim] v1.0.4` 即生效

（也可以手动把 `engine_modules` 覆盖进游戏根目录，再自己往 `enabled.txt` 加一行 `riseaim`。）

## 卸载

删除 `<游戏目录>/engine_modules/riseaim`，并从 `enabled.txt` 去掉 `riseaim` 那一行。

## 版本

| 版本 | 变更 |
|---|---|
| v1.0.4 | 新增手柄适配（Xbox/XInput 与 Switch Pro 布局）：射击键收刀拔枪 + 空弹装填（含瞄准态），免改键免驱动 |
| v1.0.3 | 左键拔刀/空弹装填改为直接读游戏内存（不再依赖外部进程、不再有本机硬编码路径），装 zip 即全部功能可用 |
| v1.0.2 | 进场满装填 + 切弹保留各弹种弹夹状态 |
| v1.0.1 | 瞄准移动中开火准星瞬移（121–133 px → 0.01–0.06 px）|
| v1.0.0 | 首个整合版：侧移、入瞄对齐、停下不瞬移、方向翻滚、蹲射 WASD、蹲射选弹 |

## Compatibility

- Built for **MHGURecomp** (the PC port of Monster Hunter Generations Ultimate) **0.20.3**, module API `api=1`.
- **No other version is tested**: the Switch original, Yuzu / Ryujinx, other ports, or any non-0.20.3 build are
  unsupported. The mod hooks engine-module APIs and hard-coded addresses matched to 0.20.3; a different build
  needs re-mapping.
- Full source (`src/`) and build notes (`docs/BUILD.md`) are included, so you can port it yourself — porting is
  mostly re-locating the address table and re-running the regression checks.

## English

A keyboard/mouse feel mod for Heavy Bowgun in the **MHGURecomp 0.20.3** PC port of
Monster Hunter Generations Ultimate, bringing *Monster Hunter Rise*-style aiming.
Unofficial; contains no game assets.

> This mod was made with AI simply because I love playing Heavy Bowgun — I don't write code myself. See `package/README_EN.md` for details.



## 适用范围

- 仅适配 **MHGURecomp**（Monster Hunter Generations Ultimate 的 PC 移植版）**0.20.3**，模块接口 `api=1`。
- **其他版本一概未测试**：Switch 原版、Yuzu / Ryujinx 等模拟器、其他移植版或非 0.20.3 的构建，均不保证可用。
  本 mod 依赖该移植版的引擎模块接口与内存布局（地址表按 0.20.3 定位），版本变了就必须重新适配。
- 仓库附带完整源码（`src/`）与构建说明（`docs/BUILD.md`），**需要的话可以自行移植到别的版本/别的移植版**；
  移植工作主要是重新定位地址表并回归验证，代码结构不用重写。

## 源码

```
src/            引擎模块 C 源码（模块入口 riseaim.c）
docs/BUILD.md   用 MSYS2 clang 编译成 riseaim.dll 的说明
package/        预编译产物 + 配置 + 文档（直接安装用）
```

编译方式见 `docs/BUILD.md`；目标为 MHGURecomp 0.20.3 的引擎模块接口（api=1）。

## 许可

代码与文档以 MIT 发布；不包含任何 Capcom / Nintendo 资源。
