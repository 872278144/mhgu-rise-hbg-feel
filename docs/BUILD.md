# Rise HBG Feel · 构建与版本检查

本项目是 MHGURecomp 的 Windows x64 引擎模块。发布目标为 `MHGU_ENGINE_MODULE_API=1`。下列命令从本仓库根目录在 PowerShell 中执行。测试使用合成数据或上游提供的免费发行包，不需要游戏数据和存档。

## 构建并测试

需要 Windows x64、Python 3.11 以上版本和 LLVM-MinGW 的 x86_64 UCRT 工具链。v1.1.7 用 clang 23.1.7 构建。请使用面向 GNU 的 Windows 工具链，脚本会检查目标架构。

```powershell
.\tools\build.ps1 -Compiler 'C:\llvm-mingw\bin\clang.exe' -Package
```

如果编译器已在 PATH 中，可以省略 `-Compiler`。脚本只使用 Python 标准库。它先编译 DLL 和三个测试程序，再运行移动逻辑与模拟宿主测试。`-Package` 用 `build\riseaim.dll` 打包，测试全新安装和保留原配置升级，并打印 DLL 与安装包的 SHA-256。省略此参数时不创建压缩包。所有构建结果都在 `build\`。

- `tests/aim_test.c` 使用模拟玩家、镜头和输入，检查不同瞄准模式、方向、动画位移、非目标状态、内存检查和诊断标记。查询次数用来比较同一模拟过程中的工作量，不能推算游戏 FPS。
- `tests/mock_host.c` 在单独进程内加载刚编译的 DLL，用合成数据覆盖已知版本、延迟就绪、禁用横移、只读探测、新版完整匹配和数种拒绝路径。模拟的 `0.24.0` 只是一组测试参数。它还检查初始化失败和退出后是否仍保留外层回调。
- `tools/package.py` 只打包安装脚本、说明、许可证、配置和 DLL。测试时在临时目录放一个空的 `mhgurecomp.exe` 占位文件，从不启动它。

## 检查新发布的 MHGURecomp

已构建测试程序后，第一条命令直接检查最新正式版，第二条可指定多个版本。

```powershell
python tools/check_ports.py latest
python tools/check_ports.py 0.21.1 0.22.1 0.22.2
```

也可以用 `.\tools\build.ps1 -Ports latest -Package` 在打包前检查最新正式版。若有带相应标签的上游 Git 仓库，可加 `--source C:\path\to\MHGURecomp` 给 Python 检查器读取本地源码。默认从上游对应版本标签读取 `runtime/actions.h` 与 `runtime/actions.c`。

检查器从 [MHGURecomp Releases](https://github.com/morerokk/MHGURecomp/releases) 获取 Windows ZIP，按 GitHub 提供的 SHA-256 校验，缓存在 `build/ports`。可用 `--cache` 指定其他目录。它将上游程序作为数据检查，不启动游戏，不执行其中的函数。

- 比对输入结构、动作名称、手柄相关动作编号和武器类别。
- 核对宿主导出、26 个游戏函数标记和 5 个宿主入口的兼容性。
- 用发布包内的 COFF 符号作为独立参照，核对运行时解析出的 8 个镜头字段及函数、38 个菜单接口。

`PASS` 表示该版本通过上述静态检查。`REVIEW` 会返回非零退出码，需查看失败项。上游若移除调试符号、调整源码格式或更换包名也可能触发复核。网络失败时不会改写兼容列表。

## 模组运行时与发布

游戏内无需运行 Python。模块检查版本、宿主接口和输入布局。对于列出的版本，特征缺失或重复时可以使用对应的已知游戏布局。对未列出的版本，24 项核心特征必须全部唯一解析，关键检查失败时停用依赖它们的功能。版本后缀和手动版本覆盖都不能为未验证版本开启已知布局。镜头和菜单接口也会独立检查。兼容检测无法保证上游任意行为变化都能自动处理。

新增已核对的版本时，应先审查差异、运行检查和模拟测试，再更新 `src/sym_resolve.c` 中的已知版本、说明与测试记录。发布版本号在 `src/version.h`。打包日期取自 `package/更新日志.md` 同版本条目。检查构建成功后将测试过的 DLL 同步到仓库的 `package/engine_modules/riseaim/riseaim.dll`。检查脚本不推送提交或发布新版本。

v1.1.8 已覆盖 0.20.3–0.20.9、0.21.0–0.21.8、0.22.0–0.22.4 与 0.23.0–0.23.4，共 26 个 Windows 包（其中 0.20.6–0.20.9、0.21.0 和 0.21.3 为上游标注的预发布版），并在 0.22.2 与 0.23.4 游戏内实测验证了瞄准横移与 240 FPS 性能。实际操作和帧率的验证步骤见 [安装与测试说明](../package/说明.md)。
