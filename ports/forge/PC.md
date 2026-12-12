# Rise Aim · PC 模拟器安装说明

**Forge 0.1.0 预览 1**　目标为 Switch 版 Monster Hunter Generations Ultimate（MHGU）1.4.0。请先在游戏属性中确认版本并备份存档。日版 MHXX、3DS 模拟器、安卓模拟器和 Windows 原生 MHGURecomp 不在此包的目标范围内。

## 选用哪种方式

- **Ryujinx 系**有 Forge 作者提供的[安装步骤](https://github.com/Fexty12573/forge/tree/v2.0.0#installing-ryujinx)。已静态核对加载器导出并在 ARM 模拟环境测试插件，未在真实模拟器内运行。
- **Eden / Yuzu 系**按标准目录提供实验支持。不同构建对 Forge、扩展模块和键盘输入的兼容性可能不同。模拟器列出模组不代表加载器或插件已经启动。若出现黑屏、闪退或不能验证 Forge，先恢复原配置，再考虑文末的离线换键工具。
- 两类模拟器使用同一个 `Emulator` 插件，完整功能需要 **Forge 2.0.0**。本包不包含加载器、游戏、密钥或固件。

## 两类模拟器共同的文件结构

1. 第一次安装时，另行下载 [Forge 官方 v2.0.0](https://github.com/Fexty12573/forge/releases/tag/v2.0.0) 的 [forge-v2.0.0.zip](https://github.com/Fexty12573/forge/releases/download/v2.0.0/forge-v2.0.0.zip)。该 ZIP 的 SHA-256 为 `8bbc1e4036af2404c4808ba988035680425d673f18c518c3568b217ba439706e`。
2. 在模拟器里右键 MHGU，按下节打开这款游戏的模组目录，记下位置后关闭模拟器。把 Forge 包里的 `forge` 和本包里的 `RiseAim` 文件夹放在该目录下，两者同级。不要把网页或说明书当模组安装。
3. 已安装同版 Forge 时沿用现有加载器。若其他模组也带有 `subsdk9` 或 `main.npdm`，先确认是否冲突。不要覆盖别人的加载器或同时放多份。首次测试只启用游戏更新、Forge 和 RiseAim。

```text
<游戏模组目录>/
  forge/
    exefs/main.npdm
    exefs/subsdk9
    romfs/nativeNX/forge/config.ini
    romfs/nativeNX/forge/…     ← 保留整个原版目录，包括字体和着色器
  RiseAim/
    romfs/nativeNX/plugins/riseaim.nro
```

## Ryujinx 系

1. 右键 MHGU → **Open Mods Directory**，按上面的结构安装。
2. 右键 MHGU → **Create Custom Configuration** 或 **Edit Custom Configuration**，在这款游戏的 CPU 设置里关闭 **PPTC** 并保存。记下原来的选项。
3. Forge 作者还建议在 **Cache Management** 中清除该游戏的 PPTC 和着色器缓存。缓存需要重建，第一次运行可能卡顿。仅针对该游戏的这两类缓存操作，不要清除存档或整个用户目录。
4. 在输入设置中开启 **Direct Keyboard Access** 以便用键盘打开 Forge 菜单。重启模拟器，确认两项模组已启用。

## Eden / Yuzu 系（实验）

1. 右键 MHGU → **Open Mod Data Location**（打开模组数据位置）。按上面的结构安装。可参考 [Eden 模组文档](https://github.com/eden-emulator/mirror/blob/master/docs/user/Mods.md)。
2. 在 **Configure Game / Properties → Add-Ons** 中确认 1.4.0 更新、`forge` 和 `RiseAim` 都已启用。保留本机原来的 CPU 设置。Ryujinx 的 PPTC 步骤不适用于这里。
3. 首次可只启用 Forge，重启后检查菜单。确认能打开 Forge 后再加 RiseAim。若宿主不能将键盘传到游戏，先核对输入设置。单凭 Insert 无反应不能断定插件不支持。

## 如何确认已生效

原版 Forge 2.0.0 发布包的 `config.ini` 使用 `key = 73`，对应 **Insert** 键。若改过菜单键，以当前配置为准。打开菜单，展开 `Rise Aim Emulator 0.1.0`，看到 `Ready` 后按《按键与实测.md》检查。若显示 `Inactive`，先核对 MHGU 版本和其他插件，再停用并反馈。

## 没有 Forge 时的备用按键

完全退出游戏并停用 RiseAim。若故障发生于启动加载器时，请先停用 Forge 以及依赖它的模组。确认原版可用后，双击本包的 `PC-Controller.html`，在本地浏览器内操作。

- 提供模拟器另存的单份手柄配置。Eden / Yuzu 常见格式是 `config/input` 下的 INI，Ryujinx 常见格式是顶层含 `left_joycon`、`right_joycon` 的 JSON。不要选全局配置。
- 选择原本的瞄准键。可只把瞄准换到 ZL，或同时将射击换到 ZR。后者还会把游戏中 A 键的确认操作换到 ZR。用页面上的表格预览后再下载，文件保留在本机。
- 下载受限时，点击「展开配置文本」，在文本框中全选复制，按页面给出的文件名另存为 UTF-8 文件。把新文件放在原配置旁，重启后选用。不支持的格式可按表手动换键。该方案影响所有武器和菜单，无法实现横移、自动装填、情境判断或方向翻滚。**不要与插件叠加使用。**

## 还原

在模拟器中切回原来的手柄配置，停用 `RiseAim` 并重启。也可退出后把它的文件夹移到模组目录外。Forge 若供其他模组使用，请保留。只有不再使用 Forge 时才考虑恢复该游戏原来的 PPTC 等设置。

[反馈问题](https://github.com/872278144/mhgu-rise-hbg-feel/issues) · [Windows 原生版 v1.1.7](https://github.com/872278144/mhgu-rise-hbg-feel/releases/tag/v1.1.7)
