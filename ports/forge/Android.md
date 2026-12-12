# Rise Aim · 官方 Android 版安装说明

**Forge 0.1.0 预览 1**　适用于官方 MHGURecomp Android APK，游戏数据为 Switch 版 MHGU 1.4.0。已核对 0.22.1 和 0.22.2 的官方 APK，未在手机上进游戏实测。建议先用手柄进行离线测试。

## 从手机导入

1. 先确认原版游戏可以运行，保留原存档的独立备份。准备好 `RiseAim-Android-v0.1.0-preview.1.zip`，不用解压。不要下载 Windows DLL 或 PC 模拟器的 Forge 加载器。
2. 同时按手柄上的 `＋` 和 `－` 打开移植版设置，进入 **Android → 导入模组（zip）**，选择上面的压缩包。英文选项是 **Import mod (zip)**。
3. 完全关闭再启动应用。在 **模组** 里确认 `RiseAim` 已启用。如果自己设置过加载顺序，把它加入列表并按游戏提示重启。避免同时启用其他重弩改键、瞄准或镜头插件。
4. 在 **模组 → 打开 Forge 菜单** 中展开 `Rise Aim Android 0.1.0`。先找 `Ready`。按住 ZL、向左右推左摇杆进行离线实测。详细按键和状态请看同目录的《按键与实测.md》。

## 手动放置

已成功导入时无需再做这一步。官方 APK 内置 Forge 支持。把整个 `RiseAim` 文件夹复制到当前文件根目录的 `mods` 下，最终路径如下。

```text
mods/RiseAim/romfs/nativeNX/plugins/riseaim.nro
```

默认文件根目录为 `Android/data/io.github.morerokk.mhgurecomp/files/`。在 Android 设置中指定过 **Files folder** 时改用所选位置。新系统限制文件管理器访问 `Android/data` 时，优先使用上面的 ZIP 导入。不要覆盖游戏的 `data/romfs`，也不要卸载或修改 APK。

## 排查和回退

- 只有 `Rise Aim Emulator`，说明选了 PC 包。关闭应用，先移出旧的 `RiseAim`，再导入安卓包。
- 找不到插件时，检查是否出现了两份 `riseaim.nro`，以及是否只复制了外层 ZIP。`Inactive` 表示兼容性检查没有通过。核对游戏数据为 MHGU 1.4.0，先只启用本模组再试。若仍失败，请停用并反馈。
- 首次测试建议把游戏和移植版手柄改键还原为默认布局，使用标准操作类型 1。插件读取游戏的手柄输入，不附加触屏按钮，不处理安卓手势或陀螺仪。其他输入只有被宿主转换为相应手柄键后才可能生效。
- 回退时在「模组」中关闭 `RiseAim` 并重启，或在完全退出后把 `mods/RiseAim` 移到模组目录以外。不要改动存档。

[上游 Android 说明](https://github.com/morerokk/MHGURecomp/blob/0.22.2/README.md#android) · [Forge 与模组](https://github.com/morerokk/MHGURecomp/blob/0.22.2/README.md#mods) · [反馈](https://github.com/872278144/mhgu-rise-hbg-feel/issues)
