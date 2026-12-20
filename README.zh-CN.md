# ViceHook：GTA VI 脚本钩子、.asi 加载器和修改器（中文说明）

![ViceHook：GTA VI 故事模式的脚本钩子和 .asi 加载器，附带完整的作弊菜单](assets/social-preview.png)

[![Release](https://img.shields.io/github/v/release/0x000NULL/vicehook?color=ff3e9a)](https://github.com/0x000NULL/vicehook/releases/latest)
[![Downloads](https://img.shields.io/github/downloads/0x000NULL/vicehook/total?color=2ee6d6)](https://github.com/0x000NULL/vicehook/releases)
[![Build](https://github.com/0x000NULL/vicehook/actions/workflows/build.yml/badge.svg)](https://github.com/0x000NULL/vicehook/actions/workflows/build.yml)

[English](README.md)

GTA VI 的 Script Hook V：插件、Lua 模组和完整的模组菜单 ViceMenu，用于离线故事模式；运行于 Xbox Series 版，支持所有 PC 兼容层。

> 本文是 [英文 README](README.md) 的中文翻译（机器翻译，欢迎母语者指正），内容以英文版为准。如两者不一致，请以英文版为准。

## 快速开始

1. **[下载最新版本](https://github.com/0x000NULL/vicehook/releases/latest)** 并解压。
2. 运行 **`install.bat`**。它会找到你的层的 mods 文件夹，并把这两个文件复制进去。
3. 启动游戏，按 **F4**（或 **RB + 十字键右**）打开 ViceMenu。

更多内容见下文 [安装](#安装)，包括每个兼容层的 mods 文件夹。

## 功能一览

- **ViceMenu：**完整的模组菜单。可生成 325 辆载具、26,566 个物体和 2,715 个行人（含 260 种动物），保镖（最多 7 人，可跟随、待命、攻击），给予武器，更换玩家模型，
  传送到命名地点和已保存的位置，改装和喷漆，车库，并可为任意菜单项设置快捷键。支持键盘（有无小键盘均可）和
  Xbox 手柄，提供英文和简体中文。
- **Lua 模组：**把一个文件夹放进 `scripts\`，ViceMenu 就会在沙盒中运行它，并在菜单里显示它自己的页面，
  还能在屏幕上画方框、线条、图形、文字和自己文件夹里的图片，读取按键、手柄和鼠标，使用定时器，并通过事件响应游戏（玩家死亡、上车、通缉等级、任务开始）和与其他模组及插件通信（0.12.0）
  （[docs/lua-api.md](docs/lua-api.md)，英文）。发布页上的 Garage 就是一个例子。0.16.0 起还能播放游戏的动画片段，并用自己的字体和像素图片绘制。没有 ViceMenu 时由
  `ViceLua.asi` 运行这些模组，所以配合 Kerosene 或不装菜单也能用；模组的页面只在 ViceMenu 里显示。
- **VISE 的 Luau 脚本：**0.17.0 起 `ViceLuau.asi` 可原样运行为 VISE 写的 `.luau` 脚本，同样放进 `scripts\`
  （[docs/luau.md](docs/luau.md)，英文）。
- **插件：**用 C++ 编写的 `.asi` 文件，思路与 Script Hook V 相同：注册脚本，用 `WAIT` 循环，调用游戏的原生函数；0.12.0 起还有与 Lua 模组共用的事件总线（`eventSubscribe`、`eventEmit`）。
  可从 [插件模板](https://github.com/0x000NULL/vicehook-plugin-template) 或 [Lua 模板](https://github.com/0x000NULL/vicehook-lua-template) 开始。
- **面向研究者：**游戏内的原生函数控制台、追踪游戏自身原生函数调用的追踪器，以及热重载。

目标：Xbox Series 版 v1.0.2.1（`game_scarlett_master.exe`，PE 时间戳 `1794606036`），运行于所有 Xbox 兼容层之下
（[docs/COMPAT.md](docs/COMPAT.md)）；之后的版本见 [docs/NEW-BUILD.md](docs/NEW-BUILD.md)。
**仅限离线故事模式；这里没有任何东西会触及在线游戏。**

**官方下载**只有本仓库的 [Releases](https://github.com/0x000NULL/vicehook/releases) 和镜像
[projects.ethanaldrich.net/vicehook](https://projects.ethanaldrich.net/vicehook/)，每个 zip 都附有 `.sha256` 校验文件（见[校验下载的文件](#校验下载的文件)）。
其他地方转发的副本，以及基于 ViceHook 制作的菜单，都不是本项目制作或检查的：遇到问题请联系其发布者。模组作者请看
[Shipping ViceHook with your mod](docs/SHIPPING.md)（英文；摘要见下文“开发者部分”）。

## 链接

| | |
|---|---|
| 项目页面、更新日志、带校验和的镜像 | [projects.ethanaldrich.net/vicehook](https://projects.ethanaldrich.net/vicehook/) |
| 全部 6,829 个原生函数，可按名称或哈希搜索 | [natives.html](https://projects.ethanaldrich.net/vicehook/natives.html)（英文） |
| 每个插件导出函数和 Lua 函数各一页，另有 Lua 示例集 | [API 参考](https://projects.ethanaldrich.net/vicehook/api.html)（英文） |
| GTA VI 脚本虚拟机的工作原理 | [NATIVES.txt](https://projects.ethanaldrich.net/vicehook/NATIVES.txt.html)（英文） |
| 带 `vicehook` 主题的模组和工具 | [github.com/topics/vicehook](https://github.com/topics/vicehook)（本项目不做检查；其中有些自带 `ViceHook.dll`） |
| 基于 ViceHook SDK 制作 | [Kerosene](https://github.com/ACDevkit/Kerosene)（[kerosene.gg](https://kerosene.gg)），故事模式的模组菜单和修改器 |
| 提问、建议、展示你的模组 | [Discussions](https://github.com/0x000NULL/vicehook/discussions) |
| 想参与？ | [good first issue](https://github.com/0x000NULL/vicehook/issues?q=is%3Aissue+is%3Aopen+label%3A%22good+first+issue%22) · [CONTRIBUTING.md](CONTRIBUTING.md)（英文） |

## 安装

1. 先在你的层（VIctory、darner、larp 或 VODKA）下运行一次游戏。
2. 解压发布包，双击 **`install.bat`**（自 0.7.0 起）。它会找到电脑上每个层的 mods 文件夹，把 `ViceHook.dll` 和
   `ViceMenu.asi` 复制过去并替换旧版 ViceHook，保留 `ViceMenu.ini`（你的设置）和其他模组，跳过未安装的层，最后列出
   它改动过的文件夹。请先关闭游戏：正在使用的 ViceHook 无法替换（脚本会提示）。它查找的位置：

   | 层 | mods 文件夹 |
   |---|---|
   | VIctory 及其分支 | `%LOCALAPPDATA%\victory\mods`（不存在时会新建） |
   | darner | `%DARNER_HOME%\mods`，否则为 `%LOCALAPPDATA%\darner\mods` |
   | larp | `%LOCALAPPDATA%\larp\mods`、`%LARP_MODS_DIR%`，以及每个 `larp.exe` 旁边和其 `bin` 文件夹旁边的 `mods` 文件夹 |
   | VODKA | `%LARP_MODS_DIR%`、`%LOCALAPPDATA%\VODKA\mods`、VODKA 启动器中设置的额外 mods 文件夹，以及每个 `vodka.exe` 旁边的 `mods` 文件夹 |

   `larp.exe` 和 `vodka.exe` 会在每个固定磁盘和你的用户文件夹中查找，最多 5 层文件夹深（可能需要一分钟）。旁边
   没有 `mods` 文件夹的副本（例如备份）会被跳过并列出。larp 和 VODKA 运行其文件夹中第一个 `ViceHook.dll`，所以同一个
   larp 或 VODKA 的文件夹中，只更新已有 ViceHook（或 `ViceMenu.ini`）的那些：在更早加载的文件夹里放一份新副本，它会
   取而代之运行，却没有你的设置和模组。都没有时，新安装放进 larp 最先加载的文件夹，或 `vodka.exe` 旁边。在命令提示符中可加选项：`install.bat -DryRun` 只说明会做
   什么，不做任何改动；`install.bat -ModsFolder D:\x\mods` 增加一个文件夹；`-SearchRoot D:\Games` 改为在那里查找；
   `-Depth 7` 查找得更深。

   自 0.9.1 起，它会读取（而不加载）mods 文件夹里已有的 `ViceHook.dll`，并按 SHA-256 识别每个官方版本。较新的
   ViceHook 会保留，连同它的 `ViceMenu.asi`。其他模组放进来的 `ViceHook.dll`（例如 Kerosene 附带的、ACDevkit 分支的
   构建）会被替换，安装程序会说出是哪个模组：如果该模组的安装程序或更新程序又放回自己的副本，ViceMenu 会在游戏中
   提示，再运行一次 `install.bat` 即可。被替换的文件如果不是官方构建，会先复制到 mods 文件夹旁边的 `ViceHook-backup`
   文件夹。如果 `ViceHook.dll` 根本不是 ViceHook（另一个同名模组），或者 Leonida Undead 的 `ZombieMode.asi` 旁边是
   其他项目的 `ViceHook.dll`（它需要那一个，而 ViceMenu 无法在其上运行），该文件夹保持原样。`install.bat -Replace`
   会照样安装，也会替换较新的 ViceHook。在 VODKA 启动器中关闭的文件保持关闭；`ViceHook.dll` 在那里关闭时，
   `ViceMenu.asi` 也不会更新。

   也可以手动安装：把 `ViceHook.dll` 和 `ViceMenu.asi`（以及其他 `.asi` 插件）复制到该层的 mods 文件夹（VIctory 为
   `%LOCALAPPDATA%\victory\mods`；如果没有 `mods` 文件夹，就新建一个）。VIctory 在启动时加载该文件夹中的每个
   DLL；ViceHook 再加载它旁边的 `.asi` 文件。
3. 像平常一样启动游戏。在游戏中按 **F4**。

在 Linux 上，用 `sh install.sh` 代替第 2 步的 `install.bat`（自 0.12.0 起）。它会找到 Wine 和 Proton 的前缀（Steam、Lutris、Heroic、Bottles、umu）。详见 [docs/INSTALL.md](docs/INSTALL.md)。

卸载时删除这两个文件即可（如果文件夹里还有别的模组要用 `ViceHook.dll`，就保留它）。ViceHook 会在同一文件夹中写出
`ViceHook.log`：
如果有什么不正常，先看这个文件。游戏崩溃后，同一文件夹中的 `ViceHook-crash.txt` 会写明崩溃发生在哪个模组中（自 0.12.0 起）。

### 其他层

ViceHook 适用于所有 Xbox 兼容层：VIctory 及其分支、darner，以及 larp 及其分支。把同样的文件复制到该层的
`mods` 文件夹。ViceHook 通过游戏自己的调试记录（`game_scarlett_master.pdb`）找到游戏，无论层把模块命名为什么，
`ViceHook.log` 都会写明它找到的是哪个模块。各层下运行过什么、何时运行：[docs/COMPAT.md](docs/COMPAT.md)。

| 层 | mods 文件夹 |
|---|---|
| VIctory、VIctory-NVIDIA | `%LOCALAPPDATA%\victory\mods` |
| foxhound 及其他 VIctory 分支 | `%LOCALAPPDATA%\victory\mods` |
| darner | `%DARNER_HOME%\mods`，否则为 `%LOCALAPPDATA%\darner\mods` |
| larp（LarpCity） | `<larp folder>\mods`、`<larp.exe folder>\mods` 或 `%LOCALAPPDATA%\larp\mods` |
| GIMZZY 的 larp 版本 | `<larp folder>\mods` 或 `<larp.exe folder>\mods`，并在 `larp.exe` 旁放 ViceHook 加载器：这个版本自己不加载模组 |
| Nerr（larp 的版本） | 与 larp 相同，但只在 Nerr 的 **Load local DLL and ASI mods** 打开时加载（`LARP_LOAD_MODS=1`，默认关闭；勾选 ASI 或 DLL 模组时，它的 Mods 页面会打开此项） |
| [VODKA](https://github.com/skuza-oss/vodka)（larp 的分支） | `<vodka.exe folder>\mods`，或 `LARP_MODS_DIR` 中的文件夹 |

可选的 ViceHook 加载器（`xinput1_4.dll`，发布页上单独的文件）只用于自己不加载模组的层，目前是 GIMZZY 的 larp 版本：
放置和移除方法见 [loader/LOADER.md](loader/LOADER.md)。

larp 会自己加载其 mods 文件夹中的每个 `.dll` 和 `.asi`，但会把 `ViceHook.dll` 旁边的 `.asi` 文件留给
ViceHook 加载，因此它们只加载一次。在这项改动之前的 larp 版本会把它们加载两次。
如果层加载了 `SDL3.dll` 并通过它读取手柄（附带 `bin\SDL3.dll` 的 larp 版本，例如 57b0877，以及 Nerr），自 0.6.0
起 ViceHook 会从层自己的读取中得到这些手柄（包括 PlayStation 手柄），因此手柄按键能到达 ViceMenu 和插件，菜单也
会像对 Xbox 手柄那样不把十字键、A 和 B 传给游戏（来自 ACDevkit 的 PR #6，由其在 larp 57b0877 下用 DualSense
测试）。这里测试的 larp dd35cab 不加载 `SDL3.dll`，而是使用系统的 XInput，ViceHook 本来就能读取。

VODKA 与 larp 一样加载模组（`ViceHook.dll` 旁边的 `.asi` 文件留给 ViceHook），并附带 `SDL3.dll`，ViceHook 会读取其
手柄。ViceMenu 的自检于 2026-12-11 在 VODKA v0.5.5（8c65543）下全部通过，包括标记点传送（ViceHook 0.6.0，1.0.2.1
版，NVIDIA RTX 3090 Ti）。

在 darner 下，**Gamepad** 输入模式的 Sony 回退和 **DualSense (Native)** 直接读取手柄，而不是通过 XInput：
ViceMenu 的手柄按键及其输入屏蔽在那里看不到这个手柄。键盘可用。darner 用 F1 打开它自己的设置菜单。

### 校验下载的文件

每个发布 zip 旁边都有 `.sha256`：在 PowerShell 中运行 `Get-FileHash ViceHook-X.Y.Z-windows-x64.zip`（或
`certutil -hashfile <zip> SHA256`），输出的哈希必须相同。发布页面还给出 `bin\ViceHook.dll` 和 `bin\ViceMenu.asi`
的 SHA-256。0.10.0 之后的版本由 GitHub Actions 从该版本的标签构建，每个文件都有证明（attestation）：用
[GitHub CLI](https://cli.github.com/) 运行

```
gh attestation verify ViceHook-X.Y.Z-windows-x64.zip -R 0x000NULL/vicehook
```

即可确认该文件由本仓库的发布工作流构建。单独的 `ViceHook.dll` 和 `ViceMenu.asi`（例如其他模组附带的）也可以这样校验。

### 杀毒软件报警怎么办

ViceHook 做的一些事情恶意软件也会做，所以即使是真正的文件，杀毒软件也可能报警：它会修改正在运行的游戏的代码（挂钩游戏的一些函数，
以及按键和手柄的读取 `GetAsyncKeyState`、XInput），会把 mods 文件夹里的每个 `.asi` 加载进游戏，文件还没有代码签名，
`install.bat` 用 `-ExecutionPolicy Bypass` 启动 PowerShell（否则 Windows 会阻止未签名的脚本）。

1. 先按上面的方法校验文件。SHA-256 或证明对不上，就删掉它：那不是我发布的文件。
2. 对得上，就是误报。只为这个文件或 mods 文件夹添加排除项，不要排除整个磁盘，也不要关闭杀毒软件。
3. 请向杀毒软件报告误报。Microsoft Defender 的地址是 <https://www.microsoft.com/wdsi/filesubmission>。然后在这里开一个
   issue，写上检测名称，方便其他人查到。

## ViceMenu

| 键盘 | 没有小键盘时（自 0.7.0 起） | Xbox 手柄 | |
|---|---|---|---|
| F4 | F4 | RB + 十字键右 | 打开 / 关闭 |
| 小键盘 8 / 小键盘 2 | 上 / 下方向键 | 十字键上 / 下 | 移动 |
| 小键盘 4 / 小键盘 6 | 左 / 右方向键 | 十字键左 / 右 | 修改数值 |
| 小键盘 5 | Enter | A | 选择 |
| 小键盘 0 | Backspace | B | 返回 |
| 小键盘 * | End | Y | 添加或移除生成收藏 |
| 小键盘 / | Home | | 为该项设置快捷键（见下文） |

两组按键同时有效。菜单打开时，它的按键不会传给游戏：小键盘按键、方向键、Enter、Backspace、End 和 Home 被拦下，
其他按键仍会传给游戏。菜单关闭后，游戏会重新收到所有按键（菜单关闭时仍按住的键，在你松开之前不会传给游戏）。在
搜索页面上，字母和数字会输入到搜索框中（不会传给游戏）。

NumLock 关闭时，小键盘发送的是方向键（小键盘 0 发送 Insert，即 ViceHook 的插件重载，除非
[`ViceHook.ini`](#vicehookini) 改了它），因此当 NumLock 关闭且某个
小键盘键是菜单键时，菜单会显示提醒：请打开 NumLock，或使用方向键、Enter 和 Backspace。菜单打开时，手柄的十字键、
A 和 B 不会传给游戏（摇杆仍然会）。这对 VIctory 通过 XInput 读取的 Xbox 手柄有效，在 larp 下对 larp 通过 SDL 3
读取的每个手柄也有效，但在 VIctory 下对 PlayStation 或其他 HID 手柄无效。

### 按键页面

主页面上的 **按键**（自 0.7.0 起）列出每个菜单键及其两个按键。选择一项，然后按新键：立即生效，并写入
`ViceMenu.ini`。Esc 取消；Delete 清除第二个按键。已经是其他菜单键或快捷键的按键会被拒绝并说明原因，页面会等待
另一个键。Esc、ViceHook 的控制台键和插件重载键（`` ` `` 和 Insert，除非 [`ViceHook.ini`](#vicehookini) 或插件改了它们）、鼠标、Shift、Ctrl、Alt、Windows 键、上下文菜单键（Apps 键）、锁定键、Pause 和 Print Screen 不能绑定。如果 ViceHook 的某个按键被改到了某个菜单键或快捷键上，该键在 ViceHook 占用期间不起作用，ViceHook 的按键改走后恢复；如果是打开键，ViceMenu 会提示，RB + 十字键右仍可打开菜单。**将菜单按键恢复
为默认** 会恢复默认按键。手柄按键不可更改。

### 快捷键

任何开关或操作都可以有一个在菜单关闭时生效的快捷键：例如无敌用 Page Up，**修理和清洗** 用 Page Down，某个生成用
F13。选中该项，按 **小键盘 /**（或 **Home**），再按要用的键：Delete 移除该项的快捷键，Esc 取消。之后该项会显示它的
按键，如 `[Page Up]`。快捷键会像选择该项一样切换开关（并显示通知）或执行操作。已经是菜单键或其他项快捷键的按键会被
拒绝。菜单打开时快捷键不生效（这些键会传给游戏）；菜单关闭时游戏和层也会收到该键，所以请选择没有被占用的键：Page Up、
Page Down，或键盘上有的 F13 到 F24。已被占用的键：VIctory 的 F1–F3 和 F7–F9；larp 和 VODKA 的 F5–F10（larp 的 F10
是它的 Controls 菜单）；darner 的 F1；ViceMenu 的 F4（打开菜单；菜单打开时还有小键盘键、方向键、Enter、Backspace、Home 和 End）；
Garage 的 F11；两个模板的 F12；ViceHook 的 Insert 重载插件，它的 `` ` `` 打开控制台（除非
[`ViceHook.ini`](#vicehookini) 改了它们）。
**按键 → 快捷键** 列出所有快捷键；选择一项即可移除。车库中的条目和当前提供的任务不能设置快捷键，因为这些页面会
随使用而变化。

### 关于

**关于** 页面显示 ViceHook 版本、游戏版本号、ViceHook 找到游戏时所在的层、绑定的原生函数数量、引擎特征码解析了几个（见下），以及 `ViceHook.log`
的位置。**复制用于错误报告** 会把这些内容以纯文本复制到剪贴板，方便提交 issue（请同时附上 `ViceHook.log`）。

引擎特征码：生成、控制台的 `pin`、flow 命令和剧情现金会调用一些不是原生函数的引擎函数。ViceHook 在游戏启动时按字节
特征码查找它们（`src/patterns.cpp`），不再使用固定地址。某个特征码没有恰好匹配一次时，用到它的功能会关闭，
`ViceHook.log` 会写明是哪一个；其他功能不受影响。

- **玩家**：无敌、回血（生命值和全部六项状态）、永不通缉、清除或设置通缉等级、警察无视你、所有人无视你、
  不倒地（no ragdoll）、隐身、无限体力、可选速度的快跑、冻结、超级跳、水上行走（步行时：九块隐形方块随你停在平静水面）、向上弹射、把另一位主角带到你身边、
  显示现金、增加现金（游戏自带的 `playercash` 作弊：+$250,000，但随身现金上限为 $20,000）。自 0.14.0 起还有：切换到另一位主角、生命恢复速度（正常、关闭、x2、x5、x10）、补满专注和无限专注、补满体力、显示钱包和藏匿现金、显示银行（支票和储蓄）、显示杰森和露西娅的关系（1 到 4）、显示热度（游戏的通缉分数）。**动作**（玩家页）有游戏自带的 1,212 个场景动作，分 20 类，还有 37,525 个动画片段（舞蹈、手势、表情等），一个一个播放。护甲、训练等级和犯罪档案在 1.0.2.1 上读不到，第一人称只能读取不能设置，[docs/VICEMENU.md](docs/VICEMENU.md) 写了原因。**更换模型**（自 0.9.0
  起）列出与 生成 → 人物 相同的分组；选择一个模型后你就成为这个模型，**变回我自己的角色**（可以设置快捷键）变回来。
  只能在步行时使用（“请先下车”）。你自己的角色会停放在你更换模型的地方（隐藏、无碰撞、冻结、不受伤害）；再次更换时，
  上一个模型的行人会被删除。页面第一行提醒：“请先存档：任务需要你自己的角色”。原理：`SET_PLAYER_MODEL` 在 1.0.2.1
  版中什么都不做（它只把请求放进一个没有代码读取的环形队列，也没有游戏脚本调用它），所以 ViceMenu 像游戏自己切换
  主角那样做：生成该模型的行人，再用 `CHANGE_PLAYER_PED`（`_0x0AB768C90340657C`，游戏以
  `(GET_PLAYER_INDEX(), ped, FALSE, TRUE, FALSE)` 调用它）把玩家切换进去。2026-12-12 在 VIctory 和 larp 下于游戏中运行过（两位主角都试过）：换过去再换回来都正常。
  以该模型死亡时会显示“Wasted”，并以同一模型复活，之后仍可变回自己的角色。会切换主角的任务照常把你从模型中换出。
  以模型身份做的存档读档时可能变成另一位主角，所以自 0.9.1 起，你是模型时游戏的自动存档会等待：ViceMenu 先把你变回
  自己的角色，游戏再存档（在载具中时，等你下车后）。暂停菜单里的存档不会被拦下：在那里存档前请先变回自己的角色。
- **武器**：爆炸子弹和一击必杀（对你瞄准的目标）、无限弹药（无需换弹），以及**给予武器**：按类别（从手枪到
  高尔夫球杆）列出的 117 种武器，名称与游戏中一致，给予方式与游戏自带的武器作弊相同（见下文 `giveWeapon`）：
  可以一次一件、一整个类别，或一次给予全部武器（自 0.6.1 起，取代了作弊武器套装，那些套装的名称不在任何游戏
  文件中）。“给予全部武器”只给武器轮盘上的 96 种（手枪到近战）；工具、体育用品和“其他”类请逐件或按类别给予。**装备套装**（自 0.14.0 起）：保存你身上的武器（最多 20 套）并重新给予，另有街头、突击、狙击、重型四个预设。
- **载具**：**外观**（涂装 1-5、车窗贴膜、霓虹灯、车轮、轮毂；游戏数据中有名称的选项会显示名称：每个涂装槽
  11 种颜色中有 9 种，例如 Harbor Grey 和 Mahogany；全部 20 种车窗贴膜，例如 Limo Tint 和 Murdered Out；4 种
  霓虹灯颜色；以及 475 种轮毂样式，按首字母分页，名称与游戏改装店中一致，例如 Davis Straight Wire Rims（自
  0.6.1 起）；车轮选项仍显示编号，因为它们是车轮位置的组合）、修理和清洗、无敌、自动修理、引擎功率（最高
  x50）、加速、急停、跳跃、翻正、修复轮胎、打开 / 关闭所有车门、上锁 / 解锁、车灯、启动引擎、安全带、隐形
  载具、爆炸、警笛（关闭、仅灯光、灯光和声音，自 0.14.0 起）。**性能部件**（自 0.8.0 起）：引擎（44 个部件）、变速箱（3）、刹车（8）和悬挂（60），即游戏部件目录中
  对应的槽，安装方式与外观相同。它们只显示编号：没有已知的部件名称，每个部件的作用也尚未在游戏中试过
  （[docs/research/performance-parts.md](docs/research/performance-parts.md)，英文）。
- **生成**：每种基础载具（325 种，按类别）、物体（26,566 种，按分类和资源包，含植被）和行人（2,715 种，24 个分类：路人、
  服务人员、帮派、剧情和任务角色、两位主角、动物），出现在你前方 5 米处；生成的载具会让你坐进去，除非你关掉这个选项。
  **搜索**全部内容：输入名称的一部分（字母、数字，`-` 代表 `_`；用空格分开的多个词必须全部匹配），最多 200 个
  结果。**收藏**（在任意生成条目上按小键盘 * 或 Y 添加或移除，以 `*` 标记）和**最近生成**（最近 20 个）。
- **可选预览**：选中载具、道具或武器列表中的单个物品时，在菜单旁显示图片。在 mods 目录中将 `VicePreviews`
  文件夹放在 `ViceMenu.asi` 旁边。文件夹内使用 `vehicles/<模型名>.webp`、`props/<模型名>.webp` 或
  `weapons/<键值>.webp`。模型名见生成列表，物品键值见 `menu/weaponlist.h`，用八位小写十六进制数字，不带 `0x`。
  建议使用 400 × 225 的图片。WebP 需要兼容的 Windows 图像解码器。没有 WebP 文件时也可以使用 PNG。
  缺少图片时菜单保持原样。车库只显示基础车型。图片单独提供，更改图片后请重启游戏：afkarxyz 的
  [VicePreviews.zip](https://github.com/afkarxyz/vicehook/releases/tag/VicePreviews)（121 MB，由其本人制作，不属于
  ViceHook）包含 13,948 张图片（所有载具、道具和武器），解压到 mods 文件夹即可。自 0.14.0 起也可以用自己的游戏文件生成这些图片，无需下载：安装 Blender 和 vicerpf 后运行 `tools/previews.py`，它会用游戏自带的模型和贴图画出每个道具和每辆没有游戏图片的载具（约每个模型一秒）。
- **道具编辑器**（生成 → 道具编辑器，自 0.8.0 起）：列出通过 ViceMenu 生成的每个道具（来自道具列表或载入的道具组）。
  选择一个后，用左 / 右键把它向东 / 西、北 / 南或上 / 下移动（步长 0.05、0.25、1 或 5 米），以及转向、前后倾斜或
  左右侧倾（步长 1、5、15 或 45 度）；移动过的道具会固定在原处。可以放平、删除它，或删除全部。**将这些道具保存为一组**
  会把每个道具的当前位置写入 .asi 旁边的 `ViceMenu props\<名称>.txt`；**载入道具组**会把其中的道具生成回原处。道具组
  只包含生成列表中的道具，按模型键记录：每行一个，`0xMODEL x y z pitch roll yaw`。
- **车库**：保存你所坐载具及你在这里为它设置的外观（仅这些；要保存整辆车的全部部件，请用 Garage Lua 模组
  [examples/garage/](examples/garage/)），最多 10 辆；可以带着外观再次生成，或删除。
- **故事**（1.0.2.1 版）：流程状态；当前提供的有名称的任务，每个都有“通过”（与控制台的 `flow pass` 相同：只对
  提供中的任务，不对进行中的任务；请先存档）；武装会自动开始的任务（与 `flow arm` 相同：它在出现的那一刻就被通过，
  不会开始），显示或清除已武装的任务。266 个任务中有 220 个有名称，来自存档编辑器的故事数据；`flow jump` 只在控制台中（实时
  跳转会丢失存档编辑器的离线跳过所保留的故事数据）。
- **传送**：到地图标记点（在标记点上方 150 米处最多等待 8 秒，游戏会在那里载入地面，否则使用标记点的高度）、
  进入最近的载具、到另一位主角身边、向前 / 向上 / 向下、穿墙飞行（no-clip：W/S 沿镜头方向，
  Space/Ctrl 上下，Shift 加速）。**保存的位置**（自 0.8.0 起）：数量不限，每个都有你输入的名称（字母、数字、空格、
  `-` 和 `_`；按住 Shift 输入大写），或立即保存为“Position N”；可以前往或删除。快捷键也可以前往某个位置
  （“Go to <名称>”）。**地标**：149 个有名称的地点，即游戏脚本数据中故事任务的起点（1.0.2.1 版，`tools/landmarks.py`），
  传送方式与标记点相同。**地点**（自 0.14.0 起）：地图自带的 1,086 个有地面的区域（`tools/placelist.py`），其中 94 个使用游戏文本中的名称，
  其余以所在区域命名；2,190 个活动地点，共 15 类（特技跳跃、商店、加油站、拍照地点等）；还有约 2,590 个游戏室内场所、最近的地点、返回上一个位置、输入坐标前往。
- **时间**：小时 ±1、预设、冻结时钟、跟随电脑时钟、游戏速度（慢动作）。
- **天气**：十一种天气、保持天气、恢复正常、雨、风速；自 0.14.0 起还有游戏可设置的全部 167 种天气、4,591 个时间循环预设、
  闪电、热成像、夜视（游戏自带的 EquipmentNightVision 时间周期预设）和海浪。
- **世界**：交通和行人密度、关闭随机警察 / 火车 / 船只、行人逃跑、重力、清理区域、前方爆炸。
- **其他**：显示坐标、速度表、清除屏幕特效、下一首电台曲目、停止镜头晃动、记录坐标、语言（自动、英文、简体
  中文）、启动时检查新版本。
- **Lua 模组**（自 0.9.0 起）：ViceMenu.asi 旁边 `scripts\` 中的模组，各有自己的页面，以及 **重新加载 Lua 模组**
  （见下文“Lua 模组”）。

### 设置（ViceMenu.ini）

ViceMenu 把设置保存在 `ViceMenu.asi` 旁边的 `ViceMenu.ini` 中：每个开关和选项（冻结和穿墙飞行除外，它们总是以
关闭状态开始）、保存的位置、按键和快捷键、收藏、最近生成、车库、语言和更新检查。它在改动后 2 秒内以及关闭菜单时写入
（先写临时文件，再改名覆盖旧文件），并在启动时读取；恢复的开关会在你进入游戏世界后生效。游戏运行时如果被别的程序（模组管理器或手动）改动，ViceMenu 会在一秒内重新读取，改动的设置如同在菜单里设置的一样生效。ViceMenu 读不懂的值保持
默认值，并会说明跳过了多少个。删除该文件即可重新开始。

```ini
[menu]
language=auto            ; auto（Windows 显示语言）、en 或 zh-CN
checkUpdates=0           ; 1：启动时向 GitHub 查询最新版本（见下文）；没有这一行时菜单会询问一次
god=1
runRate=2                ; 选项是其序号，0 = 第一个
[keys]                   ; F1..F24、NUMPAD0..NUMPAD9、A..Z、0..9、RETURN、ESCAPE、SPACE、TAB、BACK、INSERT、
open=F4                  ; DELETE、HOME、END、PRIOR、NEXT、UP、DOWN、LEFT、RIGHT、MULTIPLY、ADD、SUBTRACT、
up=NUMPAD8               ; DIVIDE、DECIMAL，或 0xNN（Windows 虚拟键码）
down=NUMPAD2
left=NUMPAD4
right=NUMPAD6
select=NUMPAD5
back=NUMPAD0
favourite=MULTIPLY
hotkey=DIVIDE            ; 为选中的项设置快捷键
up2=UP                   ; 自 0.7.0 起每个菜单键有第二个按键（none：没有第二个按键）
down2=DOWN
left2=LEFT
right2=RIGHT
select2=RETURN
back2=BACK
favourite2=END
hotkey2=HOME
[hotkeys]                ; 自 0.7.0 起：按键=该项的英文名称
PRIOR=God mode           ; Page Up（也可写 PAGEUP）
NEXT=Repair and clean    ; Page Down（也可写 PAGEDOWN）
F13=Go to Home           ; 名为 Home 的保存位置
[teleports]              ; 自 0.8.0 起：N=x y z 朝向 名称，按顺序；数量不限
1=-2349.900 -5538.300 6.950 1.571 Home   ; 朝向为弧度，与游戏给出的一致
```

上面的 `;` 注释只供阅读：文件中只有以 `;` 或 `#` 开头的整行才是注释，请不要照抄。按键页面会替你写入 `[keys]` 和快捷键。0.6 的 `ViceMenu.ini` 无需改动即可使用：原有按键保持不变，新的第二个按键使用
上面的默认值。手柄按键是固定的。0.7 的 `ViceMenu.ini` 也可以使用：它的三个 `[positions]` 槽 `p1`..`p3` 会变成保存的
位置“Position 1”..“Position 3”，设在“Go to position N”和“Save position N”上的快捷键会改为对应的位置和
“Save this position now”。

### 语言

ViceMenu 跟随 Windows 显示语言：中文系统显示简体中文，否则显示英文（可在“其他”→“语言”中或用 `language=` 修改）。
[lang/zh-CN.txt](lang/zh-CN.txt) 中的中文文本是机器翻译的：欢迎母语者指正。ViceMenu 还有其他 11 种语言（都在 [lang/](lang) 中），
把语言文件放进 ViceMenu.asi 旁边的 `ViceMenu-lang` 文件夹即可添加新语言，无需重新编译。YorangSama 的
[vicehook-zh](https://github.com/YorangSama/vicehook-zh) 分支有自己的翻译。模型、颜色、武器和轮毂名称保持游戏中的
英文名称；日志保持英文。

### 更新检查

默认关闭，除非你同意。第一次打开菜单时（`ViceMenu.ini` 中没有 `checkUpdates` 行），它会询问 **启动时检查新版本？**
（是 / 否）；答案写入 ini，之后不再询问（按返回则不作答，下次启动时再问）。之后可在“其他”中更改。选择“是”后，每次
启动时 ViceMenu 会向 GitHub 的 API 查询最新版本
（`GET https://api.github.com/repos/0x000NULL/vicehook/releases/latest`，User-Agent 为 `ViceHook`；不发送其他任何
内容），有更新的 ViceHook 时显示通知。检查失败时不会提示（日志中记录一行）。

### 测试情况

开关在打开期间会被反复应用，因为游戏自己的脚本会把同样的状态改回去。
0.2.0 时的菜单（玩家、武器、载具、传送、时间、天气、世界和“其他”页的开关和操作）于 2026-11-30 在游戏中试过，下文的控制台、追踪器、热重载和通知也一样；之后版本新增的内容按下面各段所述测试过。生成、外观和现金（0.5.0）于
2026-12-10 在 VIctory 和 larp 下的游戏中试过。

0.6.0 于 2026-12-10 在 VIctory 和 larp dd35cab 下用 ViceMenu 的自检在游戏中运行过：设置的写入和读回（以及重启后
的恢复）、搜索、收藏和车库页面、车库再次生成保存过的已涂装 banshee、给予单件武器（Duke 1922，
`HAS_PED_GOT_WEAPON` 为真，HUD 中也可见）、故事流程状态、中文页面，以及标记点传送落到地面（在 larp 下 0.15 秒，
没有原生函数出错，而 0.3.2 在那里会崩溃：issue #9；在 VIctory 下，旧版 800 米等待永远载入不了的地点现在也能
落地）。作弊武器套装在那次测试中没有给出 RPG 或手雷，且其名称不在任何游戏文件中，因此 0.6.1 改为通过
`giveWeapon` 给予整个类别。SDL 手柄和 Wine 绘图未在这里运行（见上文）。

0.6.1（轮毂、武器类别）于 2026-12-11 在 VIctory 和 larp dd35cab 下的游戏中运行过：自检给予了全部 8 把手枪；
通过控制台的 `call` 给一辆生成的 banshee 装上三种轮毂，每种的外观都与名称相符（Flower Donk Rims 是花形轮盘，
Mil-Spec Off-Road Rims 是带螺栓的钢圈，Davis Straight Wire Rims 是辐条轮）。轮毂是车轮数据中 `rims` 槽（`wheels.zmt`，
槽 joaat `5fbd8e4d`）的 586 个配方；其中 475 个是某个改装店物品的部件，该物品的名称就是选项的名称（与车窗贴膜
名称的来源相同）。哪些载具能装哪些轮毂尚未检查。

0.7.0 于 2026-12-11 在 VIctory 和 larp dd35cab 下的游戏中运行过，用它自己的 `install.ps1` 安装（在测试电脑上正好找到
两个 mods 文件夹，并跳过了三个多余的 larp.exe 副本）。ViceMenu 的自检在两者下全部通过：在按键页面设置的按键写入
`ViceMenu.ini`；把 F5 设为无敌后，菜单关闭时按 F5 打开无敌，且 F5 不能再给第二个项；更新询问只出现一次并保存答案；
关于页面显示层（“larp (larp.exe; ...)” / “VIctory (or a fork)”）和 6,820 个已绑定的原生函数；从关于页面选择
**复制用于错误报告** 后剪贴板中是这些内容；以及菜单打开时不传给游戏的按键（方向键、Enter、Backspace、小键盘按键、
End、Home、F4）。`selftest.exe` 用一个按住上方向键的替身按键读取器，通过真正的 `GetAsyncKeyState` 钩子检查这一
屏蔽。把菜单的 NumLock 状态设为关闭时，按键页面的截图显示了提醒。未用真实按键测试：菜单打开时按住某个键，以及真正
切换 NumLock。

0.8.0 于 2026-12-11 在 VIctory 和 larp dd35cab 下的游戏中运行过，从一个带 `[positions]` 槽的 0.7 `ViceMenu.ini` 开始。
ViceMenu 的自检在 VIctory 下全部通过（在 larp 下除现金作弊外全部通过，因为随身现金已经达到 $20,000 上限）：0.7 的槽
读作“Position 1”；按名称保存一个位置、返回该位置并写入 ini；传送到一个地标并落到地面；一个生成的道具上移 1 米并转向
15 度，保存为一组，删除（通过 `DELETE_ENTITY`：之后 `DOES_ENTITY_EXIST` 为假），再在同一位置和朝向载入；给一辆车装上
引擎部件且没有故障。6 个引擎特征码在两者下都已找到。未试过：性能部件对车辆的实际改变，以及用真实按键输入名称。

0.9.0 的 Lua 模组于 2026-12-11 在 VIctory 和 larp 下的游戏中运行过：Lua 宿主（ViceMenu 的 Lua 插件）和 Garage。
ViceMenu 的自检驱动 Garage 自己的菜单项，并跨越一次真正的游戏重启，在两者下全部通过。Lua 模板自己的模组（F12 上的
hello）没有在游戏中运行过。离线测试：`luatest.exe` 用模拟游戏测试插件，模板和 Garage 的测试针对 `fake-game.lua` 运行。

0.9.0 的其余部分于 2026-12-12 在 VIctory 和 larp 下（屏幕锁定时）于游戏中运行过：ViceMenu 的完整自检，新增更换模型
（换过去再换回来，两个层的存档各玩一位主角）、#18 检查（动作运行期间的按键不会让它再运行一次）以及被其他程序改写的
ViceMenu.ini 会被重新读取并保留车库，在两者下全部通过。在 VIctory 下另一轮测试换了模型、让该模型死亡（Wasted，随后
仍以该模型复活，10 秒内恢复）再变回自己的角色：通过。未通过的都是已知项：现金作弊（随身现金已到 $20,000 上限）、
“复制用于错误报告”（剪贴板为空，可能是因为会话已锁定；2026-12-11 时通过），以及 VIctory 下的保存位置（在刚生成的车里
保存，回去时高了 1.1 米，检查只允许 1 米）。

0.9.1 于 2026-12-13 以窗口模式、在存档副本上于游戏中运行过。ViceMenu 的完整自检在 VIctory 和 larp 下都通过（各 55 项
通过，0 项失败）。在 VODKA 下运行到的检查全部通过，但两次运行中 VODKA 自己的渲染器都在结束前失去了 GPU（在不同的步骤，
Windows 日志中没有驱动重置）。在 VIctory 下还测试了：Kerosene 0.11.1 与 ViceMenu 一起运行（它自己的自检 28 项全部通过；
它读取了 `ViceHook.ini`，重载键改为 F10，插件重载后恢复运行）；mods 文件夹中放入 `ZombieMode.asi` 和一个改名的第二份
副本（ViceHook 列出了 ZombieMode 需要的四个函数，该副本保持关闭并有自己的日志，运行中的副本发出警告，这些通知在第一帧
就显示在屏幕上）；以及 ViceMenu 在 Kerosene 附带的 `ViceHook.dll`（ACDevkit 的分支，0.3.4）下：它加载了，并显示提示
而不是菜单。以下三项只在离线测试中检查过：Kerosene 的热键页面更改 ViceHook 的按键、ViceMenu 的打开键再次显示提示（这两项
需要在游戏处于前台时真实按键），以及玩家在其他窗口时通知会等待。

0.10.0 的代码于 2026-12-15 以 main 的开发构建、窗口模式、在存档副本上于游戏中运行过：ViceMenu 的完整自检在 VIctory 和
larp 下都通过（各 59 项通过，0 项失败），使用的是 ACDevkit 的覆盖层（另一程序遮挡游戏时它保持隐藏）。新的 `phone` 部分
（手机上的磁贴：打开、获得焦点、选择、移除）在 VIctory 下通过，新的 `marker` 部分（放置、移动、跟随移动了 30 米的行人、
命名、移除地图标记）在两者下都通过，各 6 项。我们未测试：第二台显示器、100% 以外的缩放、Lossless Scaling 或 Magpie。

GTA VI 通过返回任务对象的异步原生函数创建实体。这是如何弄清楚的，见
[docs/SPAWNING.md](docs/SPAWNING.md)（英文）。模型键是小写模型名称的 MurmurHash3 x64_128（种子 0）的低 64 位；
`tools/spawnlist.py` 用它从游戏的文件索引生成菜单中的列表。

## Lua 模组

从 0.9.0 起，ViceMenu 可以运行 Lua 5.4 模组：每个模组是 `ViceMenu.asi` 旁边的一个 `scripts\<模组>\` 文件夹，里面有
`main.lua`。

- **菜单：**“ViceMenu > Lua 模组”列出所有模组并打开它们的页面。“重新加载 Lua 模组”会在不重启游戏的情况下重新加载全部模组，
  它和其他菜单项一样可以设置快捷键。
- **模组能做什么：**
  - 按 natives.h 中的名称调用原生函数；
  - 添加页面和菜单项；
  - 绑定快捷键；
  - 每帧运行代码；
  - 在自己的文件夹中保存文件；
  - 生成和查找模型，以及更换玩家的模型（自 0.9.1 起）；
  - 读取和安装载具部件；
  - 播放自己文件夹里的声音文件，也可以放在世界中的某个位置，离得越远越小声（自 0.14.0 起）。
- **沙盒：**模组不能访问自己文件夹以外的文件，没有 `os.execute`，也没有 `require`。
- **出错时：**出错的模组只关闭它自己，`ViceHook.log` 会记下文件名和行号。
- **完整 API：**[docs/lua-api.md](docs/lua-api.md)（英文；在发布 zip 中位于根目录：`lua-api.md`）。
- **命令行：**发布 zip 里的 `vh.bat` 可以新建、测试、打包和部署模组（[docs/vh.md](docs/vh.md)，英文）。
- **VS Code：**每个发布页都有 `vicehook-<版本>.vsix` 扩展（[vscode/README.md](vscode/README.md)，英文），可补全原生函数名、在代码旁显示游戏日志，并在游戏里运行 Lua。

安装模组：运行 `install.bat -Mod <模组.zip>`，或者直接把 zip 解压到 mods 文件夹（zip 里已经带有 `scripts\<模组>\` 文件夹）。
`install.bat -ListMods` 显示[模组列表](https://projects.ethanaldrich.net/vicehook/mods/)，`install.bat -FromList <id>`
从作者自己的发布下载并安装其中一个模组，先核对 SHA-256。
同时带有插件或修改过的游戏数据的模组可以打成一个包（zip），`install.bat -Mod` 同样可以安装，`install.bat -RemoveMod <id>`
可以移除。修改过的游戏数据也可以是散装文件，由 vicerpf 的模组加载器代替游戏自带的文件读取，无需重建归档。
制作方法见 [docs/PACKAGE.md](docs/PACKAGE.md)（英文）。

编写模组请从 [template-lua/](template-lua/)（GitHub 模板仓库 [vicehook-lua-template](https://github.com/0x000NULL/vicehook-lua-template)）开始，它自带针对模拟游戏的离线测试。

[examples/garage/](examples/garage/) 是一个完整的模组：
- 保存载具及其全部部件（喷漆、轮毂、霓虹灯、车身和配置，均从游戏中读取）；
- 用 F11 生成收藏的载具；
- “保留我的上一辆车”。

[examples/position-recorder/](examples/position-recorder/) 是一个小例子：用 `on_frame` 和 `write_file` 把你步行时的位置
记录到以制表符分隔的文件。

## 原生函数控制台

在游戏中按 **`**（1 左边的键，除非 [`ViceHook.ini`](#vicehookini) 改了它）。输入原生函数的名称和参数；结果显示在下方，每次调用及其结果也会写入
`ViceConsole.log`。这样就留下了一份记录，可以用来为仍未命名的 4,700 个原生函数命名。控制台打开时，按键不会
传给游戏或插件。

```
SET_CLOCK_TIME 12 0 0
GET_ENTITY_COORDS me false          -> $1 = (123.40, -456.70, 21.03)
SET_ENTITY_COORDS me $1 false false false false -1.0
GET_ENTITY_MODEL veh                -> $2 = 0x6B13B6B43F959856   (model keys are 64-bit)
GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD here &0 &1
```

参数可以是数字、`true`/`false`、`"text"`（它的哈希）、`me`、`veh`（你的载具）、`here`（你的位置）、表示向量的
`x y z`、表示之前结果的 `$1 $2 ...`，以及表示清零缓冲区的 `&0`…`&7`（调用后会显示其内容，用于通过指针写出结果
的原生函数）。Tab 补全名称，输入时会显示原生函数的参数类型和可信度。另有：`find TEXT`、`info NAME`、
`call 0xID cells...`（任意 id，原始单元）、`peek ADDR|$n [bytes]`、`# note`、`help`。
`overlayshot` 把覆盖层的下一帧（菜单、通知）保存为 `ViceHook.dll` 旁边的 `ViceOverlay.png`，游戏不在前台时也可以
（自 0.6.0 起）：截取游戏窗口不会包含覆盖层。
`spawn object|vehicle|ped KEY` 在你前方 3 米处生成一个（`KEY` 是 64 位模型键，例如来自 `GET_ENTITY_MODEL veh`
的键）。`tasktypes [token]`、`pin` 和 `unpin` 用于生成功能的研究。
`cash` 运行故事模式作弊 `playercash`（自 0.5.0 起；仅限 1.0.2.1 版），与 ViceMenu 的 "Add cash" 相同。

`flow` 读取并驱动故事流程（自 0.4.0 起；仅限 1.0.2.1 版，在其他版本上它会回答
`flow only knows build 1.0.2.1` 并且什么都不做）。它可以列出流程节点（`flow active`、`flow finished`），像任务结束
那样给任务内容一个结果（`flow pass`），提前“武装”会自动开始的任务、让它们在出现的那一帧就被通过（`flow arm`），
以及运行游戏自己的流程跳转（`flow jump`）。每个命令会拒绝什么、在什么条件下安全使用，以及 2026-12-02 和
2026-12-10 的游戏内测试结果，请看英文版的 [Native console](docs/CONSOLE.md) 一节。跳过故事请使用
[存档编辑器](https://projects.ethanaldrich.net/gta6-save-editor/) 的离线跳过，它会保留 `flow jump` 会丢失的记录。

用于脚本化测试时，把控制台命令写进 `ViceHook.dll` 旁边的 `ViceConsole.run`：每次文件改变时它们都会运行，即使控制台
是关闭的；`wait MS` 在命令之间暂停。输出写入 `ViceConsole.log`。

## ViceHook.ini

`ViceHook.dll` 旁边的 `ViceHook.ini`（可选，自 0.9.1 起）可以更改 ViceHook 自己的两个按键，并打开它的耗时日志：

```ini
; ViceHook.ini, beside ViceHook.dll
[keys]
console_key=`
reload_key=Insert
[debug]
perf_log=1
```

`console_key` 打开原生函数控制台，`reload_key` 重新加载插件。上面的按键就是默认值，没有该文件或该行时使用默认值。
按键写成名称，例如 `` ` ``、`Insert`、`Home`、`Page Up`、`F12`、`Num 5` 或 `Num *`，或写成虚拟键码（如
`0x2D`），写 `none`（或 `0`）表示不用按键；不能是鼠标键或手柄按键。请选打字时用不到的键：这两个键无法在控制台中输入，
也不会传给任何插件，而且每按一次重载键都会重新加载所有插件。ViceHook 不认识的按键保持默认值（`ViceHook.log` 会说明），
两行写了同一个键时它归控制台。只有以 `;` 开头的整行才是注释。请保存为纯文本：Windows 会把 UTF-8 BOM（Windows
PowerShell 的 `-Encoding UTF8` 会写入）当作第一行的一部分，使那里的节失效，除非第一行是注释（如上）；`ViceHook.log`
会对 BOM 发出警告。`perf_log=1` 每 10 秒把游戏线程的耗时写入
`ViceHook.log`：按键和手柄、插件、帧末。ViceHook 在启动时读取该文件。插件也可以在游戏运行时更改按键（`setHookKey`；
Kerosene 的 Settings > Hotkeys > Reload Plugins 就是这样做的，因为 OptiScaler 的覆盖层也用 Insert），新按键会写入该
文件（0 键写成 `0x30`）。Kerosene 自己的 ViceHook 构建读取同一个文件，因此在那里设置的按键会保留。

## 开发者部分（摘要）

以下几节面向插件作者和研究者，这里只做摘要，详细内容请看英文版：

- [Native call tracer](docs/CONSOLE.md#native-call-tracer)：在控制台中用 `trace NAME`、`trace count 10`、`trace find V1 V2 ...`
  把游戏脚本自身的原生函数调用（含参数和结果）记录到 `ViceTrace.log`，`untrace` 停止。这是弄清一个未命名原生函数
  作用的最快方法。
- [Hot reload](docs/PLUGINS.md#hot-reload)：**Insert**（除非 [`ViceHook.ini`](#vicehookini) 改了它）或控制台中的 `reload` 卸载并重新加载所有插件。插件从
  `%TEMP%\ViceHook` 中的副本加载，因此可以在游戏运行时把重新构建的 `.asi` 直接放进 mods 文件夹。插件也可以用
  `pluginsReload()` 请求同样的重载（例如模组管理器开关了某个插件；任何线程都可调用，调用者自己也会被重载），并通过
  `getPluginCount()` 和 `getPluginInfo()` 列出上次加载的插件：每个 `.asi` 带 0，或阻止它加载的 Windows 错误码。
- [导出列表](sdk/abi/exports.txt)：每个导出及其首次出现的版本。列出的导出永远不会被删除或更改，CI 会检查这一点。
  `main.h` 也是纯 C 头文件：[docs/rust.md](docs/rust.md) 有 Rust crate 和模板，以及 C 和 Zig 示例。`getHookFeature(name)` 说明某个导出在当前游戏中能否工作，
  而不只是它是否存在。
  一致性插件（[sdk/conformance/README.md](sdk/conformance/README.md)）在游戏中按这个列表检查任何 ViceHook.dll。
- 从 VISE、ScriptHook VI 或 Menyoo DX12 迁移：[docs/porting/](docs/porting/) 每种各有一篇指南，附带一个由 CI 构建的完整移植示例：
  [从 VISE](docs/porting/from-vise.zh-CN.md)（C 和 Luau）、[从 ScriptHook VI](docs/porting/from-scripthook-vi.zh-CN.md)、
  [从 Menyoo 插件](docs/porting/from-menyoo.zh-CN.md)。
- [Writing plugins](docs/PLUGINS.md)：大多数模组用 Lua 模组就够了，而且不需要编译器（见上文“Lua 模组”）。
  C++ 插件用于 Lua 做不到的事（覆盖层、直接访问引擎、你自己的线程）。SDK 是 `sdk/inc` 加上 `ViceHook.lib`（都在发布
  zip 的 `SDK/` 下）。要开始写插件，复制 [template/](template/)（GitHub 模板仓库
  [vicehook-plugin-template](https://github.com/0x000NULL/vicehook-plugin-template)）：一个 CMake 项目，用它自带的 SDK
  副本构建 `MyPlugin.asi`，并在 F12 上打开一个单项菜单（“Heal me”）；ViceMenu 没有给 C++ 插件用的菜单 API，所以模板自己
  绘制菜单。
  把插件构建为 x64 DLL，命名为 `*.asi`，链接 `ViceHook.lib`。自 0.9.1 起，插件若导出 `void ViceHookOnLoad()`
  （`extern "C"`），ViceHook 会在加载它之后立即调用，用于 `DllMain` 中不能做的事，例如启动进程；其中不能调用原生函数，
  在哪个线程上运行见 `main.h`。导出函数包括脚本注册、`WAIT`、按 64 位 id 调用原生
  函数、键盘和手柄输入（`getPadState`，自 0.6.0 起）、2D 覆盖层绘制、图片、通知、生成物件 / 载具 / 行人、
  `giveWeapon`（给予一件武器，自 0.6.0 起）、`getVehicleParts`、`addVehiclePart`、`removeVehiclePart`（读取、装上和
  拆下载具部件，自 0.9.0 起）、`holdGameSaves`、`dropHeldSaves`、`autosaveRunning`（让游戏自己的存档等待、放弃等待中的存档、
  查看自动存档是否已排队或正在写入，自 0.9.1 起；ViceMenu 在使用更换模型期间会占用存档等待，此时不要调用）、`flowRun`（控制台的 `flow` 命令，自 0.6.0 起）、`blockGameKey`（本帧
  只拦下一个键，自 0.7.0 起），以及用于错误报告的 `getNativeCount`、`getLayerName`、`getLogPath`、`getPatterns`（自 0.7.0 起）和
  `getGameBuildName`、`gameStoryKnown`（游戏版本的名称，例如 `Xbox Series 1.0.2.1`，ViceHook 不认识的版本为空；以及
  ViceHook 是否认识该版本的剧情程序，即 flow 命令和剧情现金，自 0.9.1 起），以及 `pluginsReload`（像 Insert 一样重载所有插件）、`getPluginCount`、`getPluginInfo`（上次加载的 `.asi` 文件及加载失败的原因，自 0.9.0 起），以及
  `getHookBuild`（本构建的版本和提交，例如 `0.9.1 release 1a2b3c4`：`release` 表示由 `tools/release.ps1` 构建，其他构建为
  `dev`；能证明文件是官方的只有发布页上的 SHA-256 或文件的证明（见[校验下载的文件](#校验下载的文件)），自 0.9.1 起），以及与 Kerosene 的 ViceHook 构建同名的
  `getHookKey`、`setHookKey`（ViceHook 自己的两个按键，写入 `ViceHook.ini`）、`requestPluginReload`（同
  `pluginsReload`）、`setPerfLog`（每 10 秒把游戏线程的耗时写入 `ViceHook.log`）和 `gameInView`（游戏在前台时，或另一程序在前台但游戏画面未被遮挡时为
  TRUE），均自 0.9.1 起。自 0.10.0 起（较旧的版本请用 `GetProcAddress` 查找）新增：`mapMarkerAdd`、`mapMarkerAddForEntity`、`mapMarkerMove`、`mapMarkerRemove`、`mapMarkerName`（插件自己的地图标记，可用游戏已有的文本标签作名称，放在某个位置或跟随某个实体；`style` 决定外观，如 `VH_MARKER_FRIENDLY` 是蓝点；重新加载插件时会移除）、`getTextWidth`（`drawText` 画出的文字宽度）、
  `keyToText`（按键在当前修饰键下输入的文字）、`unloadHandlerRegister`（重载卸下插件前在脚本线程上运行的处理函数，可在其中
  把游戏恢复原样；其中不能等待，生成和 `giveWeapon` 会被拒绝）、`getFlowState`、`setFlowRunning`、`getFlowActiveNodes`
  （以数值读取和停止 / 启动剧情流程）以及 `nativeWatch`（游戏脚本每次调用某个原生函数后调用插件的回调；回调可能同时在
  多个游戏线程上运行，与插件自己的脚本并行，必须立即返回，不能调用原生函数），还有 `phoneAppAdd`、`phoneAppRemove`、
  `phoneAppShown`（在游戏内手机主屏幕上、游戏自带应用之后添加插件自己的图标，最多六个；游戏会让它获得焦点并在
  `ITEM_FOCUSED` 中报告其 id，但不会显示名称，选中后也不会打开任何东西：名称和图标背后的界面需要一个 UI 模组，
  由 vicerpf 的模组加载器加载布局文件；[examples/phone-app/](examples/phone-app/) 是完整的例子：插件加图标，
  脚本用你自己的游戏文件生成 UI 模组）。自 0.11.0 起新增的绘制函数：
  `drawTextFont`（用另一种字体画 `drawText`：0 Segoe UI SemiBold、1 Impact、2-4 Bahnschrift、5 Georgia）、
  `drawPoly`（3 到 64 个点的填充多边形，奇偶规则）、`drawLine`（平头直线，宽度为窗口高度的比例，0 为细线）、`beginMask`、
  `endMask`（其间画的内容只在拉伸到整个窗口的不透明度网格允许处显示，最大 512 x 512，可嵌套）、`drawImageAdd`（把图片的光
  叠加到下面已画的内容上，如发光效果；遮罩内不画），均只能在脚本线程调用；`preloadTextures`、`releaseTexture`（在工作线程上
  预先解码纹理，最多 64 个排队；释放一个纹理，其 id 仍有效，再画时重新解码），任何线程均可；以及
  `scriptRegisterAdditionalThread`（同一模块的另一个脚本，在自己的纤程中运行，Script Hook V 的名称；`scriptUnregister`
  会结束全部）。该节还说明了
  [GTA VI 脚本虚拟机与 GTA V 的不同](docs/PLUGINS.md#how-the-gta-vi-script-vm-differs-from-gta-v)：原生函数没有名称哈希，
  参数是 8 字节单元，实体是 16 字节引用，没有脚本绘图原生函数（因此 ViceHook 有自己的覆盖层；在 Wine 下以软件
  绘制，来自 Woovie 的 PR #8）。
- [Shipping ViceHook with your mod](docs/SHIPPING.md)：ViceHook 是 MIT 许可，模组可以附带它。
- [docs/LAUNCHERS.md](docs/LAUNCHERS.md)（英文）：自 0.12.0 起，每个发布都有 `vicehook-bundle.json`，供启动器使用。
  一个 mods 文件夹里只有一个 `ViceHook.dll`，供其中所有插件使用，所以附带的方式决定了别的模组能否继续运行。Lua 模组
  不需要这些：只发布自己的 `scripts\<mod>\` 文件夹。最好不附带：写明需要哪个 ViceHook（例如“ViceHook 0.9.0 或更新”），
  并链接发布页面。如果附带：用固定版本的官方 zip 里未修改的 `bin\ViceHook.dll`，文件名不变，先用 zip 的 `.sha256`
  校验（自 0.9.1 起，每个发布页面还会给出 `bin\ViceHook.dll` 本身的 SHA-256），并在旁边附上 `LICENSE` 和 `NOTICE.md`（0.9.1 之前 zip 里的 `NOTICE.md` 还没有 MinHook 的许可证全文：请用本
  仓库的 `NOTICE.md`，或同时附上 MinHook 的 `LICENSE.txt`）。只放一份，在层的 mods 文件夹里，名为 `ViceHook.dll`：
  改了名的副本，或放在 `bin\`、游戏 `.exe` 旁边的副本也会被加载，而插件使用最先以 `ViceHook.dll` 加载的模块。自 0.9.1
  起，0.9.1 或更新版本的其他副本保持关闭，其旁边的插件不会加载（两份日志都会列出）；运行中的 0.9.1 会对其他副本发出
  警告。旧版本或其他项目的构建仍会完整运行，插件就可能运行两次；这样的构建先加载时，保持关闭的是 0.9.1 副本，两份
  日志都会提示移除或移走先加载的那个（0.9.1 副本改过名时，还会提示把它改名为 `ViceHook.dll`；先加载的那个旁边有
  `ZombieMode.asi` 时，会说明它需要那一个）。统计正在运行的 ViceHook 时，请排除关闭的副本：导出 `getHookBuild` 却不是
  `GetModuleHandleW(L"ViceHook.dll")` 返回的那个模块。安装程序应读取已有的
  `ViceHook.dll`，不要加载它（它的 `DllMain` 会启动 ViceHook 并清空旁边的 `ViceHook.log`），计算哈希并与官方 zip 中
  `bin\ViceHook.dll` 的 SHA-256 比较（`installer/install.ps1` 列出了全部官方哈希，自 0.9.1 起每个发布页面也会给出
  自己的）：同样新或更新的官方版本就保留，较旧的官方版本可以替换，未知的哈希是别的模组的构建或根本不是 ViceHook：
  保留它并告诉玩家，或先询问并备份。卸载时保留 `ViceHook.dll`：别的模组还在用。自 0.9.1 起 ViceHook 自己的
  `install.bat` 也这样读取并计算哈希；作为玩家自己安装的 ViceHook，它会保留报告更新版本的 ViceHook，不动不是
  ViceHook 的文件，替换其他项目的构建前先复制到 `ViceHook-backup`，并说出可能是哪个模组放的（见安装）。旁边的
  `ViceHook.dll` 无法运行 ViceMenu 时，ViceMenu 会在游戏中提示。修改过的构建请让 `getHookVersion` 保持起始的发布
  版本，并在 `ViceHook.log` 第一行写上你的项目名（自 0.9.1 起写在构建旁边，例如
  `ViceHook 0.9.1 (Kerosene build, dev 1a2b3c4) in …`），并保持为 dev 构建：不要用 `-DVICEHOOK_RELEASE=ON` 配置，
  也不要直接运行 `tools/release.ps1`。插件请用
  `GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), "name")` 查找较新的导出函数：直接导入的函数若该 `ViceHook.dll`
  没有，插件就无法加载（Windows 错误 127），自 0.9.1 起 ViceHook 会在 `ViceHook.log` 中列出缺少的函数，并在屏幕上提示
  该插件未加载。不要用
  `getHookVersion()` 判断有哪些函数；用了 `natives.h` 就附上模板的 `NOTICE.md`（GTA VI NativeDB，CC BY 4.0）。在
  GitHub 上给仓库加上 `vicehook` 主题，就会列在 [github.com/topics/vicehook](https://github.com/topics/vicehook)。
- [Building](docs/BUILDING.md)：Visual Studio 2022（MSVC，x64）、CMake 3.21+ 和 Python 3（自 0.9.0 起：默认构建的
  CMake 目标 `nativedb_page` 用 `tools/nativedb_page.py` 写出 `build/natives.html`，即上面的原生函数页面），以及无需
  游戏的离线测试（`selftest.exe`、`reloadtest.exe`、`overlaytest.exe`、`dirtytest.exe`（覆盖层只重绘变化部分的逻辑）、`settingstest.exe`、`luatest.exe`、
  `oldhost.exe`（在 ViceHook 0.2.0 的替身下，ViceMenu 只显示提示而不显示菜单；在不是 ViceHook 的 DLL 下拒绝加载）、
  `tools/langcheck.py`，用 `build\Release\lua.exe tools/test.lua` 运行的 `template-lua/` 和 `examples/garage/`
  自己的测试，以及 `tests\installtest.ps1`：像 `install.bat` 那样用 Windows PowerShell 5.1 在虚构的 mods 文件夹上运行
  安装程序，并用替身代替其他项目的 `ViceHook.dll`），CI 在每次推送时运行它们，并构建 `template/`。
  发布版本由发布工作流（`.github/workflows/release.yml`）从标签 `vX.Y.Z` 构建：它运行 `tools/release.ps1 X.Y.Z`
  构建、测试并打包，为每个文件生成证明，并创建草稿发布；在电脑上运行 `pwsh tools/release.ps1 X.Y.Z` 是同样的演练，其文件
  从不发布。每次运行都会检查每个已发布版本的两个 `bin` 文件都在 `installer/install.ps1` 的表中（自 0.9.1 起按发布页上的
  SHA-256），并检查两个模板与 SDK 和 Garage 的副本一致。`-Publish` 推送标签，等待工作流，下载草稿的文件并检查每个文件的
  证明和 `.sha256`；这些文件在游戏中测试过后，`-Finish` 发布草稿，把两个 SHA-256 加入 main 上的 `installer/install.ps1`，并把
  `template/` 和 `template-lua/` 推送到它们的模板仓库
  [vicehook-plugin-template](https://github.com/0x000NULL/vicehook-plugin-template) 和
  [vicehook-lua-template](https://github.com/0x000NULL/vicehook-lua-template)（每个版本一次提交）。模板的原件在
  ViceHook 中：请在这里修改，不要在它们的仓库中修改。[CONTRIBUTING.md](CONTRIBUTING.md)（英文）说明了拉取请求需要什么。
- [How it works](README.md#how-it-works)：VIctory 在游戏启动前加载 `ViceHook.dll`；ViceHook 从游戏代码中读取每个
  原生函数处理程序的 id 并按 id 绑定，不硬编码地址；每个游戏帧在同一个游戏脚本线程内运行插件脚本；每次原生函数
  调用都有保护，连续 3 次插件调用出错的原生函数在游戏重启前不再被调用。

## 其他 GTA VI 工具

同一作者：

- [GTA 6 模组工具总览](https://projects.ethanaldrich.net/gta6-modding/)（英文）：每个工具做什么，以及各兼容层的安装指南。
- [vicerpf](https://github.com/0x000NULL/vicerpf)：类似 OpenIV 的 GTA VI RPF9 归档工具：列出、提取、搜索、挂载、转换和重新打包。[项目页面](https://projects.ethanaldrich.net/vicerpf/)
- [GTA VI 存档编辑器](https://projects.ethanaldrich.net/gta6-save-editor/)：在浏览器中编辑 GTA VI 故事模式存档，无需安装。
- 格式解析（英文）：[NATIVES.txt](https://projects.ethanaldrich.net/vicehook/NATIVES.txt.html)（GTA VI 的原生函数和脚本虚拟机）、[RPF9 归档](https://projects.ethanaldrich.net/vicerpf/FORMAT.txt.html)、[存档文件](https://projects.ethanaldrich.net/gta6-save-editor/FORMAT.txt.html)

如果 ViceHook 对你有用，在 GitHub 上[点个星](https://github.com/0x000NULL/vicehook/stargazers)能帮助其他玩家找到它。

## 致谢

- letilav0：VISE 的插件头文件及其为 ScriptHook VI 插件写的头文件，ViceHook 的这两种插件宿主据此编写（MIT）。
- ACDevkit：darner 支持（#3）；读取 larp 的 SDL 3 手柄和 `getPadState`（#6，并入 0.6.0）；从 Kerosene 的 ViceHook
  构建移植的 `getHookKey`、`setHookKey`、`requestPluginReload`、`setPerfLog` 和 `ViceHook.ini` 格式（0.9.1）；可选的 `xinput1_4.dll` 加载器（0.11.0）。
- Cosatal（Leonida Undead）：`ViceHookOnLoad` 的名称和调用时机（ssyst3mfr/leonida-undead#4，0.9.1）。
- Woovie：在 Direct2D 没有 DC 目标时以软件绘制，用于 Wine（#8，并入 0.6.0）。
- ACDevkit（Kerosene 的 ViceHook 构建）：覆盖层窗口不再以游戏窗口为所有者（游戏不再因此显示为“未响应”变灰）；覆盖前台的
  游戏窗口，按各显示器的 DPI 以物理像素绘制（`ViceHook.dll` 旁放一个空的 `overlay-legacy-dpi.txt` 可关闭）；另一程序在前台
  但未遮挡游戏时覆盖层仍显示；不被 Lossless Scaling 和 Magpie 捕获并画在其缩放画面上；只重绘变化的部分；还有空 XInput
  槽位错开询问和 DLL 版本信息（#51 至 #54，0.10.0）。
- XandarNull：在 Wine 的 X11 驱动下，覆盖层显示在无边框全屏的游戏之上（#60，0.10.1）。
- DeVerino-DVR：找到了菜单打开时游戏显示为“未响应”变灰的原因（Kerosene issue #47）。
- NicolaiVdS：`getFlowState`、`setFlowRunning`、`getFlowActiveNodes`、`keyToText`、`unloadHandlerRegister`、
  `getTextWidth`、`nativeWatch`、手机磁贴和 examples/phone-app、地图标记、生成的行人可见、追踪器的指针单元和研究笔记
  （#24 至 #30、#45 至 #47、#49、#50；0.10.0）。
- Kabosune：`flow jump` 的警告（#21）、“给予全部武器”问题的原因和修复（#43）、examples/position-recorder（#44）；0.10.0。
- afkarxyz：可选的预览图片及其图片包（#19，0.10.0），以及 #18 的报告。
- M-Rocchinotti：水上行走（#32，0.10.0）。
- ItsMK1：投降和逮捕的研究笔记（#22，0.10.0）。
- acuteflower：VODKA 作为已测试的层（#14）、`pluginsReload`、`getPluginCount`、`getPluginInfo`（#16）以及实时读取
  ViceMenu.ini（#17）；0.9.0。
- Geckomacabre：金钱、载具外观和移动的研究笔记（#10）。
- YorangSama：第一个中文翻译（#2），在 vicehook-zh 中继续。
- sdelectron：larp 下标记点传送崩溃的报告（#9）。

## 许可证

ViceHook 的代码采用 MIT 许可证（[LICENSE](LICENSE)）。原生函数数据库和 `natives.h` 采用 CC BY 4.0。见
[NOTICE.md](NOTICE.md)。与 Rockstar Games、Take-Two、VIctory 或 Script Hook V 无关。
