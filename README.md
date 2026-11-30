# 崛起重弩手感 mod · Rise HBG Feel

（Rise HBG Feel）Monster Hunter Generations Ultimate（PC 移植版 **MHGURecomp 0.20.3**）的重弩键鼠手感增强 mod，
把《怪物猎人：崛起》的瞄准与射击手感搬进来。

> 非官方 mod，与 Capcom / Nintendo 无关；不含任何游戏本体资源，只提供引擎模块（DLL）与配置。

## 功能

1. 瞄准左右平移不转身（面向准星横移）
2. 一按瞄准立刻转向视角方向
3. 瞄准中停下不刺眼地瞬移
4. 瞄准中 W/A/S/D + 空格 = 前/后/左/右翻滚
5. 蹲射（勇气重弩）中 WASD 不再转动镜头
6. 蹲射选弹：滚轮翻动、左键确认、确认后直接开火
7. 空弹左键直接装填（含瞄准态）
8. 滚轮切弹药 / Ctrl+滚轮切道具栏
9. 任务开始所有弹种满装填；滚轮切弹保留各弹种弹夹状态

键位与游戏内 `mhgurecomp.ini` 同步（改键后无需改本 mod）。

## 安装

1. 关闭游戏
2. 把 `package/engine_modules` 覆盖到游戏根目录（与 `mhgurecomp.exe` 同层）
3. 确认 `engine_modules/enabled.txt` 里有单独一行 `riseaim`
4. 启动游戏，`log.txt` 出现 `[riseaim] v1.0.2` 与 `[engine modules] riseaim: loaded` 即生效

也可以把 `package` 整个文件夹放进游戏根目录，双击 `安装.bat`。

## 卸载

删除 `<游戏目录>/engine_modules/riseaim`，并从 `enabled.txt` 去掉 `riseaim` 那一行。

## 版本

| 版本 | 变更 |
|---|---|
| v1.0.2 | 进场满装填 + 切弹保留各弹种弹夹状态 |
| v1.0.1 | 瞄准移动中开火准星瞬移（121–133 px → 0.01–0.06 px）|
| v1.0.0 | 首个整合版：侧移、入瞄对齐、停下不瞬移、方向翻滚、蹲射 WASD、蹲射选弹 |

## English

A keyboard/mouse feel mod for Heavy Bowgun in the **MHGURecomp 0.20.3** PC port of
Monster Hunter Generations Ultimate, bringing *Monster Hunter Rise*-style aiming.
Unofficial; contains no game assets. See `package/README_EN.md` for details.


## 源码

```
src/            引擎模块 C 源码（模块入口 riseaim.c）
docs/BUILD.md   用 MSYS2 clang 编译成 riseaim.dll 的说明
package/        预编译产物 + 配置 + 文档（直接安装用）
```

编译方式见 `docs/BUILD.md`；目标为 MHGURecomp 0.20.3 的引擎模块接口（api=1）。

## 许可

代码与文档以 MIT 发布；不包含任何 Capcom / Nintendo 资源。
