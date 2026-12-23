# PrintSaving — Inkeys 批注保存插件

PrintSaving 0.1.0 是一个 Inkeys 原生插件（插件 ABI `0.2.0`）。它做两件事：

- **手动保存**：在主栏组件页注册一个“**保存墨迹**”按钮，把当前的白板板书与 PPT 批注导出为 UInk（`.uink`）文件；
- **自动保存并恢复**：在插件设置页提供两个开关，自动保存白板与 PPT 批注的快照，并在下次启动 Inkeys、再次打开同一份 PPT 时恢复墨迹。

插件为原生 C++（无 .NET 依赖），静态链接 CRT，**兼容 Inkeys 所支持的 Windows 7（SP1）版本**，同时支持 Windows 8 / 8.1 / 10 / 11。32 位 Inkeys 使用 x86 构建，64 位 Inkeys 使用 x64 构建。

---

## 1. 功能

| 位置 | 名称 | 作用 |
| --- | --- | --- |
| 组件页（主栏组件库） | **保存墨迹**（本地 ID `save-ink`） | 点击后把当前白板板书与 PPT 批注保存为 `.uink`；按钮文字短暂变为“保存中… / 已保存 / 无墨迹 / 保存失败”，约 2.4 秒后恢复。 |
| 插件设置页 | **自动保存并恢复 PPT 批注**（`auto-ppt`，默认开） | 自动保存 PPT 批注快照；下次启动 Inkeys 并再次放映同一份文稿时恢复批注。 |
| 插件设置页 | **自动保存并恢复白板批注**（`auto-whiteboard`，默认开） | 自动保存白板板书快照；下次启动 Inkeys 时恢复到白板。 |
| 插件设置页 | **保存位置**（`save-dir`） | 手动保存的输出文件夹；留空为 `Data\Saved\`，相对路径以插件数据目录为基准。 |
| 插件设置页 | **上次保存**（`last-save`，只读） | 显示上一次手动保存的结果、份数与位置；由插件自动更新，界面上不可编辑。 |
| 插件设置页 | **清除自动保存的快照**（`clear-snapshots` 按钮） | 删除全部自动快照并取消尚未执行的恢复；之后只有新写的墨迹才会再次自动保存。说明文字会实时显示当前快照份数与最近一次问题。 |

手动保存生成的文件：

- 白板：`whiteboard_<YYYYMMDD-HHmmss>.uink`
- PPT：`presentation_<文稿名>_<key 前 8 位>_<YYYYMMDD-HHmmss>.uink`
- 同名冲突时自动加 `_2`、`_3` 等后缀；没有可保存的墨迹时按钮显示“无墨迹”，不会写出空文件。

---

## 2. 安装

插件 ID 为 `printsaving.inkeys`，安装目录必须是：

```
<Inkeys.exe 所在目录>\Inkeys\Plugin\printsaving.inkeys\
```

1. **退出 Inkeys**。
2. 把 `out\Release\printsaving.inkeys\` 整个目录复制到上面的位置（或手动创建该目录并放入 `plugin.json`、`settings.json`、`icon.png`、`icons\`、`bin\`、`LICENSE`、`README.md`）。目录结构：

   ```
   printsaving.inkeys\
     plugin.json
     settings.json
     icon.png
     icons\save.svg
     bin\x86\PrintSaving.dll      ← 32 位 Inkeys 使用
     bin\x64\PrintSaving.dll      ← 64 位 Inkeys 使用
     LICENSE                      ← GPL-3.0 许可原文
     README.md
     Data\                        ← 首次运行后由 Inkeys / 插件创建
   ```

   目录里同时放了两套架构的 DLL；Inkeys 会按自身位数读取 `entry.win32` 或 `entry.x64`，不需要手动删除另一份。
3. 启动 Inkeys → **设置 → 插件 → 第三方插件**：开启“第三方插件”总开关，在列表里启用 **PrintSaving 批注保存**，按提示**重启 Inkeys**。
4. 打开 **组件页**，在组件库中找到 **保存墨迹**，把它加入主栏（或按 Inkeys 的组件页操作放置）。
5. 打开 **插件页 → PrintSaving 批注保存**，按需要调整“自动保存并恢复 PPT 批注 / 白板批注”开关与“保存位置”。

> 插件 ABI `0.2.0` 只在带插件宿主的 Inkeys（含 Windows 7 兼容的 Inkeys 3.x）中存在；Inkeys 2 等旧主版本没有插件页，无法加载本插件。

### Windows 7 说明

- 支持 **Windows 7 SP1 x86 / x64**（系统需满足 Inkeys 在 Windows 7 上运行所需的平台更新与驱动条件）。
- 请使用与 Inkeys 位数一致的构建：32 位 Inkeys 读取 `bin\x86\PrintSaving.dll`，64 位读取 `bin\x64\PrintSaving.dll`（安装包两份都带）。
- 插件是原生 C++ 并**静态链接 CRT**，不需要安装 .NET、VC++ 运行库；Release DLL 只依赖 `KERNEL32.dll`，导入表中的函数全部是 Windows 7 已有的 API（没有 `GetSystemTimePreciseAsFileTime`、`WaitOnAddress` 等 Windows 8+ 才有的导入）。
- 托管（.NET 10）插件在 Windows 7 上会被 Inkeys 判为“此插件需要 Windows 10 或更高版本”；本插件是原生 DLL，不受此限制。

---

## 3. 自动保存与恢复的原理

插件 ABI `0.2.0` 只提供日志、路径、任务、宿主信息、主栏组件、设置与策略服务，**没有直接读写墨迹的接口**。因此 PrintSaving 通过 Inkeys 自身的 UInk 存储与恢复会话机制工作：

1. 从 Inkeys 3.1 起，桌面 / 白板 / PPT 的墨迹以 [UInk 1.1](https://www.inkeys.top/plugin/) 分页文件写入
   `<Inkeys.exe 目录>\Inkeys\Save\Ink\`
   （`whiteboard\…`、`presentation\<文稿名>_<key8>\…`），并在 `session\` 下维护当前进程的会话 JSON（`.lock` 存活锁、`.claim` 认领锁）。
2. 插件在后台每 2 秒检查一次这些实时墨迹文件：发现白板或 PPT 墨迹有更新，就以**只读共享**方式复制到自己的数据目录
   `Data\AutoSave\`：
   - `whiteboard.uink` —— 最新白板墨迹
   - `ppt\<hostId>\ink.uink` —— 每份 PPT 一份（`hostId` 取自 UInk 文件 HeaderExtension 的 `workspaceType=2` 项）
   - `snapshots.txt` —— 快照清单（来源路径、修改时间、大小、文稿 key 等）
   - `autosave-floor.bin` —— 快照下限时间（清除快照后避免旧墨迹立刻被重新保存）
   插件**从不写入** Inkeys 的存储目录。
3. 每次 Inkeys 启动、插件收到启动回调时，如果开关开启且存在快照，插件在 `Inkeys\Save\Ink\session\` 写入一份恢复登记：
   `pid` 为 0、`workspace` 为 `"presentation"`、`recoverInk` 为 `true`、`clean` 为 `false`，并把白板 / PPT 快照登记为未结算内容。随后 Inkeys 自己的恢复扫描把它当作“上次未正常结束的会话”认领：
   - 白板墨迹被装入白板；
   - PPT 墨迹按文稿 `key` 进入待取用列表，本次运行中打开同一份 PPT 时由 Inkeys 接管并恢复。
4. 恢复完成后 Inkeys 会继续写入自己的实时墨迹文件，插件在下一个周期把新内容覆盖回快照。只要快照还在，每次启动都会按开关重新登记；在设置里点“清除自动保存的快照”或把对应开关关掉即可停止恢复（关掉开关后，下次启动不再登记，已有恢复动作不会在本次运行中途撤销）。

数据目录（`<插件目录>\Data\`，由宿主保证存在）：

| 文件 | 说明 |
| --- | --- |
| `AutoSave\whiteboard.uink`、`AutoSave\ppt\<hostId>\ink.uink` | 自动快照 |
| `AutoSave\snapshots.txt` | 快照清单（换行分隔的文本，字段以制表符分隔） |
| `AutoSave\pending-restore.txt` | 尚未被 Inkeys 扫描改写的恢复登记记录；下次启动若内容已变化会被清理 |
| `autosave-floor.bin` | 快照下限时间（8 字节 FILETIME） |
| `Saved\` | 默认的手动保存输出目录 |

### 注意与限制

- **自动保存有延迟**：插件复制的是 Inkeys 已经落盘的墨迹；Inkeys 自身按固定间隔写盘，最后 1–2 秒内尚未落盘的笔画可能不在快照里。手动保存同理，保存的是最近一次落盘的墨迹，而不是屏幕截图。
- **恢复只在启动时发生**：开关改动后自动保存立即生效，但“本次启动是否恢复”在插件启动时已经决定，下一次启动才按新开关执行。
- **白板只保留最新一份快照**，PPT 按文稿分别保留；快照会一直保留到被新墨迹覆盖或手动清除。清除后再打开白板 / PPT，只有之后新写的墨迹才会重新产生快照。
- **PPT 匹配依赖 key 一致**：快照以 UInk HeaderExtension 的 `hostId` 作为文稿键。Inkeys 正常情况下同一份文稿的会话 `key` 与 `hostId` 一致；如果某个版本改用另一种 key（例如 GUID 文本）而 `hostId` 未同步，可能出现 PPT 恢复登记无法被 Inkeys 接管的情况，此时白板恢复与手动保存仍然可用。
- **不处理桌面模式墨迹**：自动保存与手动导出只覆盖白板与 PPT 批注。
- 依赖 Inkeys 内部目录结构与会话 JSON 格式（`Inkeys\Save\Ink`、`session\*.json`）。Inkeys 升级若改动这套存储或把插件启动回调挪到恢复扫描之后，需要相应更新插件；排查时先看 Inkeys 日志里 `PrintSaving` 开头的行。

---

## 4. 从源码构建

### 环境

- Visual Studio 2022（或更新）的“使用 C++ 的桌面开发”工作负载，平台工具集 **v143**，C++20，Windows 10 SDK；
- 目标平台：`Win32`（x86）、`x64`（`ARM64` 配置也已提供，需要安装 ARM64 生成工具）；
- 可选：Inkeys 插件 SDK。设置环境变量 `InkeysPluginSdkPath` 指向 SDK 根目录（其下应有 `build\Inkeys.Plugin.props` 与 `build\Inkeys.Plugin.targets`）。工程会在导入 `Microsoft.Cpp.props` 之后导入 SDK props，在 `Microsoft.Cpp.targets` 之后导入 SDK targets。**没有 SDK 也能构建**：条件导入会跳过，工程直接使用自带的 `src\abi.h`（与宿主 `Plugin\abi.h` 内容一致，未作修改）。

### 构建步骤

1. 用 Visual Studio 打开 `PrintSaving.sln`（或 `PrintSaving.vcxproj`）。
2. 选择 `Release` + `Win32`，生成；再选择 `Release` + `x64`，生成。
3. 每次 `Release` 构建后，`PrintSavingPackage` 目标会把插件内容与本次架构的 DLL 汇总到 `out\Release\printsaving.inkeys\`。两个架构都构建后，该目录即可直接复制到 `Inkeys\Plugin\` 下使用。

命令行等价示例（在“Developer Command Prompt for VS”中，于 `PrintSaving` 目录执行）：

```bat
msbuild PrintSaving.sln /m /p:Configuration=Release /p:Platform=Win32
msbuild PrintSaving.sln /m /p:Configuration=Release /p:Platform=x64
```

如果使用 ARM64 生成工具并构建了 `Release|ARM64`，需要手动在 `plugin.json` 的 `entry` 增加 `"arm64": "bin/arm64/PrintSaving.dll"`（当前清单只声明了已随包提供的 x86 与 x64，避免宿主在缺少 arm64 DLL 时查找失败）。

### 关键工程设置（Windows 7 兼容）

| 设置 | 值 | 原因 |
| --- | --- | --- |
| 预处理器宏 | `_WIN32_WINNT=0x0601;WINVER=0x0601;NTDDI_VERSION=0x06010000` | 固定 Windows 7 基线；源码 `src\TargetWin7.h` 也在包含任何 Windows 头文件前兜底定义。 |
| 运行库 | Release `/MT`（`MultiThreaded`），Debug `/MTd` | 静态 CRT，目标机无需 VC++ 运行库 / UCRT 更新；Release DLL 只依赖 `KERNEL32.dll`。 |
| 链接器 | `MinimumRequiredVersion=6.01`、`ModuleDefinitionFile=src\PrintSaving.def` | PE 子系统版本 6.01；x86 下通过 `.def` 固定导出名 `InkeysPluginCreate`、`InkeysPluginGetAbiVersion`（不带 `_` 修饰），x64 同样适用。 |
| 同步与线程 | Win32 SRW 锁 + `CONDITION_VARIABLE` + `_beginthreadex` | 不使用 `std::mutex` / `std::condition_variable` / `std::thread`：MSVC 14.52 的 STL 在 x86 目标下会把 `std::mutex` 引入 `GetSystemTimePreciseAsFileTime`（Windows 8 起才有），导致 DLL 在 Windows 7 上无法加载。 |
| 文件 API | 只用 `CreateFileW` / `FindFirstFileW` / `MoveFileExW` 等 Windows 7 已有接口 | 不依赖 `std::filesystem` 或 Windows 8+ API。 |

源码文件编码遵循 Inkeys 插件约定：`.h` / `.cpp` 为 UTF-8 带 BOM + CRLF；`.json` / `.md` / `.vcxproj` / `.sln` / `.svg` / `.def` 为 UTF-8 无 BOM + CRLF。

### 源码结构

| 文件 | 职责 |
| --- | --- |
| `src\PrintSaving.cpp` | 插件入口与主体：服务查询、设置订阅、主栏组件 `save-ink`、后台线程、手动导出、自动快照统计、恢复登记调用。 |
| `src\InkBridge.cpp/.h` | 与 Inkeys 墨迹存储的桥：定位实时墨迹与会话、复制快照、维护清单与下限时间、生成恢复会话、子目录清理、手动导出。 |
| `src\UInkProbe.cpp/.h` | 只读解析 UInk 文件头与 HeaderExtension（MessagePack 子集），用于校验文件类型并取出白板 / PPT 的 `hostId` 等元数据。 |
| `src\MiniJson.cpp/.h` | 小型 JSON 读写器，用于读写 Inkeys 实时会话记录与插件生成的恢复登记。 |
| `src\TargetWin7.h` | 固定 Windows 7 基线宏，必须在所有 Windows 头文件之前包含。 |
| `src\abi.h` | 插件 ABI 0.2.0 头文件副本（原样复制自 Inkeys 宿主，未改动）。 |
| `src\PrintSaving.def` | x86 导出名定义。 |
| `plugin.json` / `settings.json` / `icon.png` / `icons\save.svg` | 插件清单、设置声明、插件图标与主栏按钮图标。 |
| `LICENSE` | GNU General Public License v3.0 原文（GPL-3.0-only）。 |
| `tests\fixtures\*.uink` | 用于本地验证 UInk 解析与快照逻辑的官方样例（不随插件安装包分发）。 |

主栏按钮图标 `icons\save.svg` 为 24×24 单 `<path>`、`fill-rule="evenodd"`、主题占位色 `rgba(10,0,7,0)`（白色向下箭头 + 托盘）；插件图标 `icon.png` 为 256×256 PNG。

---

## 5. 故障排查

- **插件列表里看不到或加载失败**：确认目录名与清单 ID 完全一致（`printsaving.inkeys`），`bin\x86\PrintSaving.dll` 或 `bin\x64\PrintSaving.dll` 存在且与 Inkeys 位数一致，Inkeys 支持插件 ABI `0.2.0`，并查看 Inkeys 日志。
- **按钮不出现在组件库**：确认已在第三方插件总开关开启后启用本插件并重启；组件页里手动把“保存墨迹”加入主栏。
- **点击“保存墨迹”提示“无墨迹”**：当前没有已落盘的白板或 PPT 墨迹；先书写并稍等片刻，或确认 `Inkeys\Save\Ink` 下存在实时墨迹文件。
- **自动恢复没有生效**：确认 `Data\AutoSave` 里有快照、对应开关开启、Inkeys 版本带恢复会话机制（重启后 `Inkeys\Save\Ink\session` 下应出现本插件写入的登记记录）；关掉开关或在设置里清除了快照则不会恢复。若启动时 Inkeys 尚未开始恢复扫描而插件启动回调晚于扫描，也会导致登记未被接管。
- **Windows 7 上提示不是有效的 Win32 应用 / 找不到入口点**：确认使用了与系统位数匹配的 DLL（32 位用 `bin\x86`，64 位用 `bin\x64`）以及支持 Windows 7 的 Inkeys 版本；官方 Release 构建不会导入任何 Windows 8+ 才有的 API。

---

## 6. 开源许可

Copyright (C) 2026 ArcLight

本项目基于 **GNU General Public License v3.0**（`GPL-3.0-only`）开源。你可以依据自由软件基金会发布的 GNU 通用公共许可证第 3 版的条款复制、修改和分发本插件；本插件不提供任何担保，包括适销性或特定用途适用性的默示担保。完整条款见 [LICENSE](LICENSE) 或 <https://www.gnu.org/licenses/gpl-3.0.html>。

- 插件清单 `plugin.json` 的 `license` 字段声明为 `GPL-3.0-only`；
- 插件自有源码文件（`src\*.cpp`、`src\*.h`、`src\PrintSaving.def`，以及 `src\abi.h` 之外的工程文件）头部均带 `SPDX-License-Identifier: GPL-3.0-only`；
- `src\abi.h` 为原样复制自 Inkeys 宿主项目的接口头文件，未作修改，其许可归原项目所有；
- 分发修改版或衍生作品时请继续遵循 GPL-3.0 的条款（包括提供对应源码与保留许可声明）。
