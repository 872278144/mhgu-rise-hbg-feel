# 崛起重弩手感mod（v1.1.5）

为 `MHGURecomp 0.20.3 ~ 0.21.1` 移植版重弩（HBG）提供接近《怪物猎人：崛起》的键鼠与手柄操作手感，内置 **Xbox / Switch Pro / PS4 三手柄自动识别与手动切换布局**、手柄键位自定义、**三档手柄右摇杆灵敏度调节**、**原生狩技直通投递（无需开启 `HunterArtKeys=1`）** 与诊断导出。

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
| **功能键**（修饰键） | `LB` | `L` | `L1` | `pad_func=LB` |
| 奔跑 | `RB` | `R` | `R1` | `pad_run=RB` |
| 慢走 | 轻推左摇杆 | 轻推左摇杆 | 轻推左摇杆 | 无（`pad_walk` 已移除） |
| 切换弹药（上 / 下） | `LB+Y` / `LB+A` | `L+X` / `L+B` | `L1+△` / `L1+✕` | `pad_ammo_up=FUNC+Y` / `pad_ammo_down=FUNC+A` |
| 切换道具栏（左 / 右） | `LB+X` / `LB+B` | `L+Y` / `L+A` | `L1+□` / `L1+○` | `pad_item_left=FUNC+X` / `pad_item_right=FUNC+B` |
| 狩技 1 / 2 / 3 | `RB+X` / `RB+Y` / `RB+B` | `R+Y` / `R+X` / `R+A` | `R1+□` / `R1+△` / `R1+○` | `pad_art1=RB+X` / `pad_art2=RB+Y` / `pad_art3=RB+B` |
| 菜单键（原生） | `View/Menu` | `−/+` | `Share/Options` | 保留原生 |
| 手柄类型显示布局 | SDL3 自动识别 + 热插拔 | 菜单可手动切换 `Xbox/Switch Pro/PS4` | 仅改显示不改绑定 | `pad_layout=auto` |
| 十字键 | 原生镜头控制（游戏内需把十字键设为「视角」） | 原生 | 原生 | 不占用 |

### 3. v1.1.5 新增：Xbox / Switch Pro / PS4 三手柄适配 + 修复按 RB 误举枪瞄准

- **修复按 RB 只跑不瞄准（按绑定推导 + 吞原生 R）**：`tier0_hunt_bits_for_btn()` 改为按 `[Gamepad]` 绑定推导，彻底移除 `RB`（及 `dash_zr=1` 下 `RT`）写死的 `WEAPON_R` 位；任务内持重弩（`FIELD + HBG`）且 `pad_aim` 未绑到 `RB`/`RT` 时自动吞掉原生 `R`（日志 `native_R=stripped`），兼容重置系统设置（`SplitDashWeaponR=0`），`RB+X/Y/B` 狩技与手动改绑 `pad_aim=RB` 均正常；局外/城镇/菜单/聊天仍 `taken=0` 零干预。
- **SDL3 自动识别 + 热插拔**：通过 `SDL3.dll`（`SDL_GetGamepads` / `SDL_GetGamepadType` + USB VID `045E/054C/057E` 兜底）自动识别 Xbox / Switch Pro / PS4 手柄并实时响应热插拔；无法读取 SDL 时回退 Xbox 且功能零退化。
- **手动切换（兼容 BetterJoy / DS4Windows）**：菜单新增 **「手柄类型 [自动▾] / 当前识别：... / [重新识别]」**，支持 `[Gamepad]` `pad_layout=auto|xbox|switch|ps4`（`ini_version=5`，自动无损保留 `v1.1.3`/`v1.1.4` 已有键位与灵敏度）；BetterJoy / DS4Windows 虚拟 Xbox 手柄用户可直接手动锁定 `Switch Pro` 或 `PS4`，已有绑定值不变。
- **物理位置为真相**：切布局不改动任何绑定值、冲突判定仍按物理位置，菜单/状态提示/日志/诊断全部按当前布局渲染（如 `LB+X` 在 Switch 显示 `L+Y`、PS4 显示 `L1+□`）；Xbox 布局与 `v1.1.4` 零回退。

### 4. 兼容性、狩技直通与手柄三档灵敏度（v1.1.4 ~ v1.1.5）

- **支持 MHGURecomp 0.20.3 ~ 0.21.1**：运行时 ARM32/PE 签名扫描解析 24 个 guest 地址（日志 `[riseaim/sym] port=… exports_ok=1`），未知版本自动尝试签名扫描兜底。
- **无视游戏「操作类型」**：任务内持重弩一律按 mod 14 项崛起键位生效，不受操作类型 1/2/3 影响，绝不双触发。
- **狩技原生直通投递（`art_delivery=native`）**：默认 `HunterArtKeys=0` 直接生效（无需改 `mhgurecomp.ini`）；支持冷却/忙碌不吞条、未装备狩技菜单与日志提示（注：MHGU 狩技槽位数由狩猎风格决定：强袭/炼金 3 槽、公会 2 槽、勇气/武士道/空战 1 槽）。
- **蹲射选弹确认修复**：蹲射选弹弹窗自动放行物理 `B` 确认弹药（含 `pad_crouch=B` 与自定义组合如 `Y+B`），确认后 `B` 正常退出蹲射。
- **菜单内三档手柄右摇杆灵敏度**：在 `Insert` 菜单中直接通过 `<` 滑条 `>` 实时调节 **视角 (`pad_cam_sens`) / 瞄准 (`pad_aim_sens`) / 蹲射 (`pad_crouch_sens`)**（`0.50~2.00` 步进 `0.05`，优先级 蹲射 > 瞄准 > 视角，仅手柄生效不影响键鼠），并修复瞄准横移双倍转向与蹲射默认过快问题；升级至 `ini_version=4` 自动保留 `v1.1.3` 自定义键位。
- **与 `GU-CraftWheel` 快捷轮盘共存**：默认狩技在 `RB+X/Y/B` 与轮盘零冲突；若绑定到 `LB+*` 菜单将黄字提示。
- **只在任务内持重弩时生效**：城镇 / 集会所 / 菜单 / 聊天 / 打开 `F1` 或 `Insert` 覆层（`suppress=1 overlay=1`）时 **`taken=0`**，关闭覆层自动恢复 `taken=14`。

### 4. v1.1.4 新增：三档手柄灵敏度 + 狩技直通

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

## 安装方法

**方式一（推荐，双击就行）**：把整个「崛起重弩手感mod」文件夹放进游戏根目录（和 `mhgurecomp.exe` 同一层），双击里面的 `安装.bat`，它会自动复制文件并把 `riseaim` 写进 `engine_modules\enabled.txt`。

**方式二（手动）**：

1. **关闭游戏**（确保 `mhgurecomp.exe` 未在运行）。
2. 将本压缩包解压后的 `engine_modules` 文件夹，**直接复制到游戏根目录并选择覆盖合并**（例如 `E:\MHGU-PC\Windows-MHGURecomp\`，使 `riseaim.dll` 与 `rise_aim.ini` 位于 `<游戏目录>\engine_modules\riseaim\`）。
3. 检查 `<游戏目录>\engine_modules\enabled.txt`：
   - 确保文件内包含单独一行 `riseaim`。
   - 若该文件不存在，请新建并在其中写入一行 `riseaim`；若里面已有其他模块名称，请另起一行追加 `riseaim`，**不要覆盖原有内容**。
4. 启动游戏即可。可在游戏根目录 `log.txt` 中看到以下两行日志确认生效：
   - `[riseaim] v1.1.5 ...`
   - `[engine modules] riseaim: loaded ...`

---

## 卸载方法

关闭游戏后，直接删除 `<游戏目录>\engine_modules\riseaim` 整个文件夹即可（详细三步见 [卸载.md](卸载.md)）。

---

## 已知限制

- **只针对重弩**：切为其他武器时模组会自动保持静默，不改变原版操作手感。
- **不改游戏本体文件**：不会替换或修改任何游戏本体可执行文件与资源包。
- **不改 `mhgurecomp.ini`**：安装、运行、改键和卸载均不会改动游戏主配置文件。
- 支持 `MHGURecomp 0.20.3 ~ 0.21.1`（实测通过）；未来新版本会自动尝试签名扫描解析。

---

## 常见问题

**Q：启动后功能没有生效怎么办？**
请确认：
1. `<游戏目录>\engine_modules\riseaim\` 目录下同时存在 `riseaim.dll` 和 `rise_aim.ini`。
2. `<游戏目录>\engine_modules\enabled.txt` 中已有单独一行 `riseaim`。
3. 检查 `<游戏目录>\engine_modules\riseaim\rise_aim.ini` 中 `Enabled=1` 且 `ProbeOnly=0`。
4. 查看游戏根目录 `log.txt`，确认出现 `[riseaim] v1.1.4`、`art_delivery=native` 与 `[engine modules] riseaim: loaded`。

**Q：会和 `GUWheelCursor` 或其他 Forge/romfs mod 冲突吗？**
不会。本模组通过引擎模块目录独立加载，不占用或覆盖 Forge mod 文件，可与 `GUWheelCursor` 等共存。

**Q：如何临时关闭而不删除文件？**
打开 `<游戏目录>\engine_modules\riseaim\rise_aim.ini`，将 `Enabled=1` 改为 `Enabled=0`，保存后重启游戏即可。
