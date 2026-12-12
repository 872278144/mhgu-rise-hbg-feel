# 崛起重弩手感 mod · Android 与 PC 模拟器预览分支

**当前分支为 Forge 0.1.0 预览 1。** [下载预览版](https://github.com/872278144/mhgu-rise-hbg-feel/releases/tag/forge-v0.1.0-preview.1) · [安卓安装](ports/forge/Android.md) · [PC 模拟器安装](ports/forge/PC.md) · [按键和实测](ports/forge/Playtest.md) · [源码和验证范围](ports/forge/README.md) · [English](ports/forge/English.md)

目标为 MHGU 1.4.0。安卓包供官方 MHGURecomp APK 使用。PC 包需另装 Forge 2.0.0，Ryujinx 系有上游安装指引，Eden / Yuzu 系为实验支持。两包均未在真实游戏中测试。下方 Windows DLL 的用法与功能仅适用于原生 Windows 版。

## Windows 原生版 · v1.1.7

适用于 **Windows x64 的 MHGURecomp 0.20.3 至 0.22.2**。键鼠和手柄共用一份 `riseaim.dll`，支持 Xbox、Switch Pro 和 PS4 布局、游戏内改键与三档摇杆灵敏度。

[下载安装包](https://github.com/872278144/mhgu-rise-hbg-feel/releases/download/v1.1.7/MHGU-RiseHBGFeel-v1.1.7.zip) · [更新日志](package/更新日志.md) · [构建与新版检查](docs/BUILD.md) · [English](package/README_EN.md)

## 这次更新

- **瞄准横移**　修正部分瞄准模式下横向输入被忽略的问题。按角色当前的瞄准行走状态和实际移动输入计算方向，保留准星朝向。修正镜头更新计数器的识别。
- **瞄准时的性能**　默认关闭定时镜头日志和额外采样。同一帧内复用已通过的内存区域检查，减少设置复制和线程等待。模拟中重复 10,000 帧相同动作，区域查询从 310,000 次降至 20,000 次。此数据只衡量调用次数，实际帧率需在游戏内测量。
- **版本识别**　新增 0.21.2 至 0.22.2。启动时自动识别版本，检查输入布局和函数接口。未列出的版本只有在 24 项核心特征都能唯一解析时才会启用依赖它们的功能。新版变化较大时，部分功能可能停用，需要更新模组。不会联网下载或自行替换 DLL。
- **验证范围**　已静态检查上游的 19 个 Windows 发布包和对应版本源码，包含 0.22.1 与 0.22.2。已用模拟宿主加载本版 DLL，测试移动逻辑、异常处理与退出。**v1.1.7 尚未在游戏内实测。**

## 安装与升级

1. 完全退出游戏，建议先备份已有的 `engine_modules\riseaim`。
2. 解压下载的安装包，将**内含 `安装.bat` 的文件夹**放到 `mhgurecomp.exe` 旁边。打开文件夹，双击 `安装.bat`。升级会保留已有的 `rise_aim.ini`、其他模块和游戏主配置。
3. 启动游戏，查看根目录的 `log.txt`。确认有 `[riseaim] v1.1.7` 和 `[engine modules] riseaim: loaded`。启用横移时还应出现 `[riseaim/strafe] installed aim_strafe=1`。

也可以手动将 `riseaim.dll` 放入游戏目录下的 `engine_modules\riseaim\`，首次安装时一并复制 `rise_aim.ini`，并在 `engine_modules\enabled.txt` 中单独加一行 `riseaim`。升级时只替换 DLL 即可。

## 核对瞄准横移与帧率

- 在离线任务中使用重弩，站在平地上。按住鼠标右键，依次按 A、D、松手、再反向移动。手柄用 LT 加左摇杆左右移动。观察人物是否左右平移、准星是否保持原朝向、松开移动后是否停止。再试一次原有改键和空弹自动装填。
- 固定相同场景、视角、画质和帧率上限，各测 30 秒的站立、原地瞄准、瞄准横移。把 `[RiseAim]` 的 `Enabled` 设为 `0` 并重启，重复同样操作作对照。结束后改回 `1`。对照期间保持 `CameraDiagnostics=0`、`trace_on_jump=0`、`trace_always=0`。
- 如果只有横移没生效，先确认 `Enabled=1`、`ProbeOnly=0`、`aim_strafe=1`，去掉旧的 `port_version_override` 并重启。复现后按 Insert，进入本模组设置并选择「导出诊断」。打开模块目录下的 `riseaim_diag.txt`，找到 `[Aimed movement]`。

| 诊断字段 | 含义 |
|---|---|
| `guest_state=1` | 核心地址就绪。0 表示仍在等待，-1 表示校验失败 |
| `aim_strafe_active=1` | 横移功能已加载 |
| `camera_counters=1` | 已识别两项镜头计数器 |
| `aim_seen=1`、`walk_seen=1` | 本次启动后已看到瞄准和符合条件的瞄准行走 |
| `lateral_basis_seen=1` | 收到有效横向输入并计算了移动方向 |
| `root_basis_seen=1`、`animation_rotated=1` | 对应的移动或动画调整已运行。不同动作可能只经过其中一条路径 |

如需反馈，提供移植版版本号、键鼠或手柄、上述两行状态和帧率对照即可。请勿公开完整诊断文件、用户名、个人路径或存档。需要短时记录镜头日志时，可在 `[RiseAim]` 中设 `CameraDiagnostics=1` 并重启，排查完再关闭。

---

## 默认键位说明

### 1. 键鼠默认键位（跟随 `mhgurecomp.ini`）
- `WASD`：移动
- `鼠标左键`：射击 / 收刀态按左键直接拔刀
- `鼠标右键`：瞄准（按住）
- `R`：拔刀 / 装填
- `E`：收刀
- `空格`：翻滚
- `左Shift`：奔跑
- `C`：蹲下
- `滚轮`：切弹药
- `Ctrl+滚轮`：切道具栏

> 说明：键鼠设置会自动读取并跟随游戏根目录 `mhgurecomp.ini` 中的 `[Actions.Kbm.Weapon.HBG]`，在游戏内改键后无需修改模组配置。

### 2. 手柄默认键位与三手柄键面对应（Xbox / Switch Pro / PS4）
| 动作 | Xbox | Switch Pro | PS4 | 配置文件键名 (`rise_aim.ini` `[Gamepad]`) |
|---|---|---|---|---|
| 瞄准 | `LT` | `ZL` | `L2` | `pad_aim=LT` |
| 射击（含收刀拔枪 / 空弹装填） | `RT` | `ZR` | `R2` | `pad_shoot=RT` |
| 收刀 | `X` | `Y` | `□` | `pad_sheathe=X` |
| 装填 | `Y` | `X` | `△` | `pad_reload=Y` |
| 翻滚 | `A` | `B` | `✕` | `pad_dodge=A` |
| 交互 / 确定 | `B` | `A` | `○` | `pad_interact=B` |
| **蹲射**（持枪） | `B` | `A` | `○` | `pad_crouch=B` |
| **蹲下**（潜行） | `L3` | `L3` | `L3` | `pad_sneak=L3` |
| **锁定目标** | `R3` | `R3` | `R3` | `pad_lock=R3` |
| **功能键**（修饰键 / 轻点回正视角） | `LB`（轻点 `≤180ms` 原生回正/锁定回正；长按为修饰键） | `L` | `L1` | `pad_func=LB` / `pad_func_tap_ms=180` |
| 奔跑 | `RB` | `R` | `R1` | `pad_run=RB` |
| 慢走 | 轻推左摇杆 | 轻推左摇杆 | 轻推左摇杆 | 无（`pad_walk` 已移除） |
| 切换弹药（上 / 下） | `LB+Y` / `LB+A` | `L+X` / `L+B` | `L1+△` / `L1+✕` | `pad_ammo_up=FUNC+Y` / `pad_ammo_down=FUNC+A` |
| 切换道具栏（左 / 右） | `LB+X` / `LB+B` | `L+Y` / `L+A` | `L1+□` / `L1+○` | `pad_item_left=FUNC+X` / `pad_item_right=FUNC+B` |
| 狩技 1 / 2 / 3 | `RB+X` / `RB+Y` / `RB+B` | `R+Y` / `R+X` / `R+A` | `R1+□` / `R1+△` / `R1+○` | `pad_art1=RB+X` / `pad_art2=RB+Y` / `pad_art3=RB+B` |
| 菜单键（原生） | `View/Menu` | `−/+` | `Share/Options` | 保留原生 |
| 手柄类型显示布局 | SDL3 自动识别 + 热插拔 | 菜单可手动切换 `Xbox/Switch Pro/PS4` | 仅改显示不改绑定 | `pad_layout=auto` |
| 十字键 | 原生镜头控制（游戏内需把十字键设为「视角」） | 原生 | 原生 | 不占用 |

### 3. v1.1.6 新增：轻点 LB 原生回正/锁定回正 + 切弹/切道具原生预览与音效

- **轻点 LB = 原生 L（视角回正 / 锁定怪物回正），长按 LB = 功能键**：按下 `LB`（`pad_func`）并在 `pad_func_tap_ms=180` 毫秒内松开且期间未按组合键时，松开瞬间补发原生 `FIELD_L`（`dash_zr=1` 下 `FIELD_ZL`）脉冲，交由游戏原生逻辑完成视角回正（锁定怪物状态下直接回正到怪物）；按住超过阈值或触发任意 `LB+*` 组合键时照旧剥离原生 `L`，组合键、左键拔刀、蹲射与快捷轮盘零影响；`pad_func_tap_ms=0` 可退回 `v1.1.5` 行为（向后兼容且支持热加载）；局外/菜单/村庄 `0` 误触发。
- **切弹药 / 切道具原生预览气泡与切换音效**：键鼠滚轮、`Ctrl+滚轮` 以及手柄 `LB+Y/A` / `LB+X/B` 切换后，均自动弹出游戏原生 5 格弹药/道具预览气泡（停留约 `550ms` 自动收起，且仅作用于 HUD 渲染不阻断开火）并播放原生切换音效（`FN_UI_SE(0, 7)`）；通过运行时 ARM32 签名扫描定位 6 个 HUD/音效入口（`0.20.3 ~ 0.21.1` 全命中），不改游戏 UI 资源、不使用假提示框。

### 4. v1.1.5 新增：Xbox / Switch Pro / PS4 三手柄适配 + 修复按 RB 误举枪瞄准

- **修复按 RB 只跑不瞄准（按绑定推导 + 吞原生 R）**：`tier0_hunt_bits_for_btn()` 改为按 `[Gamepad]` 绑定推导，彻底移除 `RB`（及 `dash_zr=1` 下 `RT`）写死的 `WEAPON_R` 位；任务内持重弩（`FIELD + HBG`）且 `pad_aim` 未绑到 `RB`/`RT` 时自动吞掉原生 `R`（日志 `native_R=stripped`），兼容重置系统设置（`SplitDashWeaponR=0`），`RB+X/Y/B` 狩技与手动改绑 `pad_aim=RB` 均正常；局外/城镇/菜单/聊天仍 `taken=0` 零干预。
- **SDL3 自动识别 + 热插拔**：通过 `SDL3.dll`（`SDL_GetGamepads` / `SDL_GetGamepadType` + USB VID `045E/054C/057E` 兜底）自动识别 Xbox / Switch Pro / PS4 手柄并实时响应热插拔；无法读取 SDL 时回退 Xbox 且功能零退化。
- **手动切换（兼容 BetterJoy / DS4Windows）**：菜单新增 **「手柄类型 [自动▾] / 当前识别：... / [重新识别]」**，支持 `[Gamepad]` `pad_layout=auto|xbox|switch|ps4`（`ini_version=5`，自动无损保留 `v1.1.3`/`v1.1.4` 已有键位与灵敏度）；BetterJoy / DS4Windows 虚拟 Xbox 手柄用户可直接手动锁定 `Switch Pro` 或 `PS4`，已有绑定值不变。
- **物理位置为真相**：切布局不改动任何绑定值、冲突判定仍按物理位置，菜单/状态提示/日志/诊断全部按当前布局渲染（如 `LB+X` 在 Switch 显示 `L+Y`、PS4 显示 `L1+□`）；Xbox 布局与 `v1.1.4` 零回退。

### 5. 兼容性、狩技直通与手柄三档灵敏度（v1.1.4 ~ v1.1.5）

- 前几个版本引入了运行时版本检测和签名解析。
- **无视游戏「操作类型」**：任务内持重弩一律按 mod 14 项崛起键位生效，不受操作类型 1/2/3 影响，绝不双触发。
- **狩技原生直通投递（`art_delivery=native`）**：默认 `HunterArtKeys=0` 直接生效（无需改 `mhgurecomp.ini`）；支持冷却/忙碌不吞条、未装备狩技菜单与日志提示（注：MHGU 狩技槽位数由狩猎风格决定：强袭/炼金 3 槽、公会 2 槽、勇气/武士道/空战 1 槽）。
- **蹲射选弹确认修复**：蹲射选弹弹窗自动放行物理 `B` 确认弹药（含 `pad_crouch=B` 与自定义组合如 `Y+B`），确认后 `B` 正常退出蹲射。
- **菜单内三档手柄右摇杆灵敏度**：在 `Insert` 菜单中直接通过 `<` 滑条 `>` 实时调节 **视角 (`pad_cam_sens`) / 瞄准 (`pad_aim_sens`) / 蹲射 (`pad_crouch_sens`)**（`0.50~2.00` 步进 `0.05`，优先级 蹲射 > 瞄准 > 视角，仅手柄生效不影响键鼠），并修复瞄准横移双倍转向与蹲射默认过快问题；升级至 `ini_version=4` 自动保留 `v1.1.3` 自定义键位。
- **与 `GU-CraftWheel` 快捷轮盘共存**：默认狩技在 `RB+X/Y/B` 与轮盘零冲突；若绑定到 `LB+*` 菜单将黄字提示。
- **只在任务内持重弩时生效**：城镇 / 集会所 / 菜单 / 聊天 / 打开 `F1` 或 `Insert` 覆层（`suppress=1 overlay=1`）时 **`taken=0`**，关闭覆层自动恢复 `taken=14`。

### 6. v1.1.4 新增：三档手柄灵敏度 + 狩技直通

- 菜单（Insert → 手柄设置）内可直接调 **视角 / 瞄准 / 蹲射** 三档右摇杆灵敏度（0.50~2.00，步进 0.05，即时生效，只影响手柄不碰鼠标）
- 狩技改为 **原生直通投递**（日志 `art_delivery=native`），不再依赖 `mhgurecomp.ini` 的 `HunterArtKeys`；`RB+X/Y/B` 与 `LB+X/Y/B` 六种绑定均可发动；冷却/忙碌时不误触
- **蹲射键不再撞"确认弹药"**：选择弹药弹窗期间 `B` 原样交给游戏（`siege_select_fix=1`）
- 若菜单/日志提示「未检测到已装备的狩技」：是角色没有装狩技（强袭/炼金 3 槽、公会 2 槽、空战/武士道/勇气 1 槽）

---

## 手柄改键与游戏内菜单设置

模组提供**游戏内独立设置页**与 **INI 热加载** 两种改键方式（完全独立于键鼠，**绝不修改** `mhgurecomp.ini`）：

1. **游戏内菜单修改（推荐）**：
   - 键盘按 `Insert`（或手柄按 `Start + Back` / 键盘按 `F1` 打开设置 → `Mods` → `Open the Forge menu`），即可打开独立窗口 **「Rise Aim - 手柄设置 (Rise HBG)」**。
   - 每个动作支持绑定 **1~2 个按键**（主键 + 副键）：点击按键按钮后直接按下手柄按键即可改绑（按 `Esc` 取消），也可以点左右 `<` `>` 步进切换或 `X` 清空副键。
   - 支持一键 **「恢复默认 / Reset Defaults」**，改完自动写入 `engine_modules\riseaim\rise_aim.ini` 并立即生效，无需重启游戏。
2. **手动编辑配置文件（支持热加载）**：
   - 打开 `<游戏目录>\engine_modules\riseaim\rise_aim.ini` 的 `[Gamepad]` 段直接编辑（如 `pad_art1=RB+X`），保存后切回游戏约 0.2 秒内自动热加载生效。
   - 可用按键名：`A`、`B`、`X`、`Y`、`LB`、`RB`、`LT`、`RT`、`L3`、`R3`、`DPAD_UP`、`DPAD_DOWN`、`DPAD_LEFT`、`DPAD_RIGHT`、`None`（也兼容 `ZL/ZR/L1/R1/L2/R2/LStick/RStick` 等别名）。
3. **冲突保护规则**：
   - 同一手柄按键不允许同时绑定两个动作；发生冲突时菜单与日志会明确报错（`CONFLICT`）并拒绝生效，保留上一份有效配置，不会静默覆盖。
   - 写入不存在的键名会记录 `ERROR` 日志并回退默认键位，不会崩溃。

---

## 功能清单

1. **瞄准左右平移不转身（面向准星横移）**：按住瞄准键时横移，猎人保持面朝准星方向横向平移，不再原地转身。
2. **一按瞄准立刻转向视角方向**：进入瞄准时，角色立即对齐当前镜头朝向，指哪瞄哪。
3. **瞄准中停下不瞬移**：瞄准平移过程中松开移动停下时，准星与镜头保持稳定，不发生方向回弹或瞬移跳变。
4. **瞄准中带方向翻滚**：瞄准期间配合方向键与翻滚键，可按对应方向直接前/后/左/右翻滚回避。
5. **蹲射（勇气重弩）中方向移动不再转动镜头，准星瞄准独立可控**。
6. **蹲射选弹界面：滚轮翻动、左键确认、确认后可直接开火**。
7. **空弹左键/手柄射击键直接装填（含瞄准态）**：弹匣打空后按射击键立即开始装填。
8. **滚轮切弹药 / Ctrl+滚轮切道具栏（键鼠）** + **功能键 + Y/A 切弹药、功能键 + X/B 切道具（手柄）**。
9. **进场满装填 + 切弹保留弹夹状态**：进入狩猎任务时背包内所有有库存弹种默认满弹夹，切弹按弹种各自保留弹夹余弹（0 库存保持 0，装填正常扣减背包）。
10. **手柄崛起键位适配与内置自定义菜单（Xbox / Switch Pro）**：默认按崛起重弩手感，支持手柄直接拔枪/空弹装填、自定义 1~2 键与游戏内 Forge 独立菜单页，免装第三方驱动或映射软件。

---

## 卸载方法

关闭游戏后，直接删除 `<游戏目录>\engine_modules\riseaim` 整个文件夹即可（详细三步见 [卸载.md](package/卸载.md)）。

---

## 已知限制

- **只针对重弩**：切为其他武器时模组会自动保持静默，不改变原版操作手感。
- **不改游戏本体文件**：不会替换或修改任何游戏本体可执行文件与资源包。
- **不改 `mhgurecomp.ini`**：安装、运行、改键和卸载均不会改动游戏主配置文件。
- v1.1.7 的验证范围与实机检查方法见本文开头。

---

## 常见问题

**Q：启动后功能没有生效怎么办？**
请确认：
1. `<游戏目录>\engine_modules\riseaim\` 目录下同时存在 `riseaim.dll` 和 `rise_aim.ini`。
2. `<游戏目录>\engine_modules\enabled.txt` 中已有单独一行 `riseaim`。
3. 检查 `<游戏目录>\engine_modules\riseaim\rise_aim.ini` 中 `Enabled=1` 且 `ProbeOnly=0`。
4. 查看游戏根目录 `log.txt`，确认出现 `[riseaim] v1.1.7`、`art_delivery=native` 与 `[engine modules] riseaim: loaded`。

**Q：会和 `GUWheelCursor` 或其他 Forge/romfs mod 冲突吗？**
本模组独立加载，不覆盖 Forge 文件。若其他模组也改变输入或镜头，建议单独启用本模组做对照。

**Q：如何临时关闭而不删除文件？**
打开 `<游戏目录>\engine_modules\riseaim\rise_aim.ini`，将 `Enabled=1` 改为 `Enabled=0`，保存后重启游戏即可。
