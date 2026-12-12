# Rise Aim · Android 与 PC 模拟器预览版

**Forge 0.1.0 预览 1** · 目标游戏为 Switch 欧美版 MHGU 1.4.0。两个包均为 32 位 ARM Forge 插件，手柄优先。此分支不改变 [Windows 原生版 v1.1.7](https://github.com/872278144/mhgu-rise-hbg-feel/releases/tag/v1.1.7)。[下载预览版](https://github.com/872278144/mhgu-rise-hbg-feel/releases/tag/forge-v0.1.0-preview.1) · [English](English.md)

| 环境 | 安装包 | 当前证据 |
|---|---|---|
| 官方 MHGURecomp Android APK | [Android 安装](Android.md) | 0.22.1、0.22.2 的 APK 静态核对和原版加载器、解释器模拟测试 |
| PC / Ryujinx 系 | [PC 安装](PC.md) | 官方 Forge 2.0.0 有安装说明，已核对导出接口并运行模拟测试 |
| PC / Eden、Yuzu 系 | [同一 PC 包](PC.md) | 实验性。需该构建能启动 Forge，未验证加载器能否运行。含离线按键备用工具 |

**三个环境均未在真实游戏中测试。** 目前可测试瞄准横移、停步、方向翻滚、移动射击时的准星保护、情境改键、空弹装填输入和蹲射请求。按住扳机拔出或装填后须松开再按。原生动作仍取决于游戏状态。请看[按键、限制、会话开关和实测表](Playtest.md)。

## 实现范围

- Android 使用宿主自带 Forge。插入瞄准输入时兼顾移植版的独立 WeaponR 位。模拟器版沿用 Switch 的实际 R / ZR 操作角色。**两个包里的文件同名，内容不同，不要混装。**
- 插件通过 [Forge 2](https://github.com/Fexty12573/forge/tree/v2.0.0) 的公开接口注册游戏回调。以当前模块基址定位，先检查 1.4.0 的段布局与已重定位的数据引用。初始化未通过时不启用操作修改。这项检查不能保证其他游戏或版本兼容。
- 只在识别到本地重弩和近期的任务更新时处理操作。保留菜单输入通道，暂停、道具栏、蹲射选弹等情况交还原有处理。每次游戏更新最多采样一次移动方向，保留原有动画的垂直位移。Forge 输入快照的时机由宿主决定。
- `PC-Controller.html` 在本地生成独立配置副本。只适用于没有使用插件的情况。格式参考 [Eden 独立配置](https://github.com/eden-emulator/mirror/blob/master/src/yuzu/configuration/input_profiles.cpp)、[Qt 控制器设置](https://github.com/eden-emulator/mirror/blob/master/src/qt_common/config/qt_config.cpp) 和常见 Ryujinx JSON。该工具不上传文件。
- 插件不联网、不更改 APK、不附带游戏数据、加载器或密钥。没有自动更新。新版本若仍提供兼容接口与游戏布局，现有插件可能直接可用。若加载器、输入语义或游戏布局变动，需要复检并按需修改。

## 构建

从仓库根目录或解压后的 Forge 源码包根目录运行。需要 Python 3.11 以上、支持 ARMv7 目标的 Clang 和 LLD。发布构建使用 Windows x64、Python 3.12 和 LLVM-MinGW 23.1.7。构建脚本仅使用 Python 标准库，不下载内容。源码包保留了 `ports/forge` 目录结构。

```sh
python ports/forge/build.py
python ports/forge/package.py
```

在 `build/forge` 生成 `Android.nro`、`Emulator.nro` 和中间文件。安装包与 SHA-256 清单位于 `build/forge/dist`。可用 `--cc`、`--ld` 指定编译器和链接器。`--skip-native` 只做交叉编译。发布前要运行完整测试。

## 可重复检查

建议用独立 Python 环境。以下命令均在根目录运行。离线换键工具测试需要 Node.js 20 或更高版本。

```sh
python -m pip install unicorn==2.1.4 lz4==4.4.5 pyelftools==0.33
python ports/forge/tests/run_arm.py
node ports/forge/tests/profile_test.mjs
python ports/forge/tests/check_packages.py
```

- 原生 C 测试遍历 65,536 种输入字和整圈 65,536 个角度，检查透传、状态切换和方向误差。
- ARM 测试在两个模拟地址布局上直接执行构建出的 NRO，核对 11 个回调、状态切换、非本地角色、菜单、失败回退和 6 种不匹配布局。模拟事件使用合成数据。没有执行原版游戏。
- 网页测试核对两种操作类型、INI / JSON 参数、拒绝不合格输入、下载内容和文本备用方式。安装包测试检查文件清单和压缩包完整性，执行包内插件，再从源码包重编并逐字节比较。复现发布文件请使用相同工具链、Python 和 zlib 版本。

另行下载以下官方发布资产，保持原文件名并放在同一目录。如使用 `references`，可运行下方命令。校验值在 `tests/check_releases.py` 中，校验失败时不会继续解析相应文件。

- [Android-MHGURecomp.0.22.1.apk](https://github.com/morerokk/MHGURecomp/releases/tag/0.22.1)
- [Android-MHGURecomp.0.22.2.apk](https://github.com/morerokk/MHGURecomp/releases/tag/0.22.2)
- [forge-v2.0.0.zip](https://github.com/Fexty12573/forge/releases/tag/v2.0.0)

```sh
python ports/forge/tests/check_releases.py references
```

此步骤比对 Android 的 Forge 接口名称、生命周期事件和实际定义的游戏函数，以及模拟器版插件所需的 Forge 公开导出。静态匹配不证明调用行为和性能。验证新版本时，应先核实官方资产和 SHA-256，更新测试中的版本条目，再检查对应源码并实测。

### 上游加载器与解释器

另行准备 [MHGURecomp 的 0.22.1](https://github.com/morerokk/MHGURecomp/tree/0.22.1) 和 [0.22.2](https://github.com/morerokk/MHGURecomp/tree/0.22.2) 两套源码，分别解压到下列命令对应的目录。不要传入游戏安装目录。脚本在临时目录编译上游 `modorder.c`、`loader.c`、`interp.c`、`simd_int.c`、`neon.c`，关闭 JIT，使用模拟的 Forge 服务和角色输入执行安卓包，每版运行 1,000 帧。此测试使用 64 位主机，需能在进程内保留上游要求的虚拟地址区间。

```sh
python ports/forge/tests/check_runtime.py MHGURecomp-0.22.1 --package build/forge/dist/RiseAim-Android-v0.1.0-preview.1.zip
python ports/forge/tests/check_runtime.py MHGURecomp-0.22.2 --package build/forge/dist/RiseAim-Android-v0.1.0-preview.1.zip
```

所有官方参考文件都由测试人员另行获取。发布包不含这些文件。测试通过后仍需在对应设备上验证加载、按键冲突、动作、镜头、帧率和退出。
