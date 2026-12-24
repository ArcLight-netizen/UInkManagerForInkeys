# UInkManager — Inkeys 墨迹管理插件

UInkManager 0.2.0 是一个 Inkeys 原生插件（插件 ABI `0.2.0`，ID `uinkmanager.inkeys`）。它围绕 Inkeys 的 UInk（`.uink`）墨迹文件提供：

- **保存墨迹**：主栏组件按钮，把当前白板板书与 PPT 批注快速导出到保存文件夹；
- **墨迹另存为**：把当前正在书写的白板或 PPT 墨迹另存为指定位置的单个 `.uink` 文件；
- **导入墨迹**：选择 `.uink` 文件并登记导入（白板墨迹或对应 PPT 文稿的批注）；
- **自动保存与恢复**：自动保存白板与 PPT 批注的快照，并在下次启动 Inkeys 时恢复；
- **白板保存管理**：可关闭白板自动保存，或让每次启动 Inkeys 后首次打开的白板默认是空白新白板，并用“加载已保存的白板板书”按钮手动找回之前保存的板书；
- **随行墨迹**：让 PPT 与一个同目录同名的 `.uink` 文件作伴（`物理课.pptx` ↔ `物理课.uink`），可自动把批注保存回去，也可在下次启动时自动加载。

插件为原生 C++（无 .NET 依赖），静态链接 CRT，**兼容 Inkeys 所支持的 Windows 7（SP1）版本**，同时支持 Windows 8 / 8.1 / 10 / 11。32 位 Inkeys 使用 x86 构建，64 位 Inkeys 使用 x64 构建。

> 0.2.0 起插件更名为 **UInkManager**：ID 由 `printsaving.inkeys` 改为 `uinkmanager.inkeys`，DLL 由 `PrintSaving.dll` 改为 `UInkManager.dll`。安装前请删除旧版 `Inkeys\Plugin\printsaving.inkeys\` 目录；旧版数据目录不会自动迁移（快照与随行墨迹重新生成即可）。

---

## 1. 功能与设置项

### 1.1 主栏组件（组件页）

| 名称 | 本地 ID | 作用 |
| --- | --- | --- |
| **保存墨迹** | `save-ink` | 点击后把当前白板板书与 PPT 批注全部导出到“保存位置”：白板 `whiteboard_<时间>.uink`，PPT `presentation_<文稿名>_<key 前 8 位>_<时间>.uink`。按钮文字短暂变为“保存中… / 已保存 / 无墨迹 / 保存失败”，约 2.4 秒后恢复。 |

### 1.2 插件设置页

| 位置 | ID | 默认 | 说明 |
| --- | --- | --- | --- |
| 自动保存与恢复 | `auto-ppt` | 开 | 自动保存 PPT 批注快照；下次启动 Inkeys 并再次放映同一份文稿时恢复。 |
| 自动保存与恢复 | `auto-whiteboard`（**白板自动保存**） | 开 | 自动保存白板快照，并在下次启动 Inkeys 时恢复到白板（开启 `wb-new-on-open` 时只保存、不自动恢复）。关闭后不再自动保存白板快照，也不会自动恢复白板；已有快照保留，可用“加载已保存的白板板书”手动加载。 |
| 白板保存管理 | `wb-new-on-open` | 关 | **打开白板时默认开启新白板**：启动 Inkeys 后首次打开白板始终是空白新白板，不自动恢复上次的白板板书。若“白板自动保存”仍开启，当前新白板继续保存供手动加载，但不会自动恢复。手动加载按钮不受本开关限制。 |
| 白板保存管理 | `load-whiteboard` 按钮（**加载已保存的白板板书**） | — | 弹出系统“打开”对话框选择已保存的白板 `.uink`（默认定位到 Inkeys 自带白板保存目录 `Inkeys\Save\Ink\whiteboard\` 中最新的日期文件夹），登记为下次启动 Inkeys 时装入白板；按钮说明文字显示结果。 |
| 随行墨迹 | `companion-auto-load` | 关 | **自动加载随行墨迹**：启动 Inkeys 时，把已记录 PPT 同目录同名的 `.uink` 登记为待恢复批注，打开该 PPT 时自动加载。 |
| 随行墨迹 | `companion-auto-save` | 关 | **自动保存随行墨迹**：放映 / 批注 PPT 时在后台读取 PowerPoint 当前文稿路径，把该文稿的墨迹自动覆盖保存为 PPT 同目录同名 `.uink`（内容未变时不重写）。 |
| 手动保存、另存与导入 | `save-dir` | 空 | “保存墨迹”的输出文件夹；留空为 `Data\Saved\`，相对路径以插件数据目录为基准。 |
| 手动保存、另存与导入 | `last-save` | 只读 | 显示上一次“保存墨迹”或“墨迹另存为”的结果与位置，由插件自动填写，界面上不可编辑。 |
| 手动保存、另存与导入 | `save-as` 按钮（**墨迹另存为**） | — | 弹出系统“另存为”对话框，把**当前正在书写的场景**（白板或 PPT）另存为一个 `.uink` 文件。默认目录为“保存位置”，默认文件名白板为 `whiteboard.uink`、PPT 为 `<展示名>.uink`。不会允许覆盖 Inkeys 正在写入的实时墨迹文件。 |
| 手动保存、另存与导入 | `import-ink` 按钮（**导入墨迹**） | — | 弹出系统“打开”对话框选择 `.uink` 文件并登记导入。按钮说明文字会显示登记结果或失败原因。**导入在下次启动 Inkeys 时生效**（见 §3.4）。 |
| 手动保存、另存与导入 | `clear-snapshots` 按钮（**清除自动保存的快照**） | — | 删除 `Data\AutoSave\` 中的全部自动快照并取消尚未执行的恢复；不影响 PPT 目录中的随行墨迹文件，也不删除已登记的导入（导入会在下次启动被消费）。说明文字实时显示快照份数。 |

“清除自动保存的快照”清除后，只有之后新写的墨迹才会重新进入自动快照。

---

## 2. 安装

插件 ID 为 `uinkmanager.inkeys`，安装目录必须是：

```
<Inkeys.exe 所在目录>\Inkeys\Plugin\uinkmanager.inkeys\
```

1. **退出 Inkeys**（如装过旧版 PrintSaving，先删除旧的 `Inkeys\Plugin\printsaving.inkeys\`）。
2. 把 `out\Release\uinkmanager.inkeys\` 整个目录复制到上面的位置。目录结构：

   ```
   uinkmanager.inkeys\
     plugin.json
     settings.json
     icon.png
     icons\save.svg
     bin\x86\UInkManager.dll      ← 32 位 Inkeys 使用
     bin\x64\UInkManager.dll      ← 64 位 Inkeys 使用
     LICENSE                      ← GPL-3.0 许可原文
     README.md
     Data\                        ← 首次运行后由 Inkeys / 插件创建
   ```

3. 启动 Inkeys → **设置 → 插件 → 第三方插件**：开启“第三方插件”总开关，在列表里启用 **UInkManager**，按提示**重启 Inkeys**。
4. 打开 **组件页**，在组件库中找到 **保存墨迹**，按需加入主栏。
5. 打开 **插件页 → UInkManager**，按需设置自动恢复、随行墨迹两个开关与保存位置。

> 插件 ABI `0.2.0` 只在带插件宿主的 Inkeys（含 Windows 7 兼容的 Inkeys 3.x）中存在；Inkeys 2 等旧主版本没有插件页，无法加载本插件。

### Windows 7 说明

- 支持 **Windows 7 SP1 x86 / x64**（系统需满足 Inkeys 在 Windows 7 上运行所需的平台更新与驱动条件）。
- 请使用与 Inkeys 位数一致的构建：32 位 Inkeys 读取 `bin\x86\UInkManager.dll`，64 位读取 `bin\x64\UInkManager.dll`（发布包两份都带）。
- 原生 C++ 并**静态链接 CRT**，不需要安装 .NET、VC++ 运行库；Release DLL 的依赖只有 Windows 7 SP1 自带的系统 DLL：`KERNEL32.dll`、`USER32.dll`、`COMDLG32.dll`、`ole32.dll`、`OLEAUT32.dll`，导入表中没有 Windows 8+ 才有的 API（如 `GetSystemTimePreciseAsFileTime`、`WaitOnAddress`、`GetTempPath2`）。
- 托管（.NET 10）插件在 Windows 7 上会被 Inkeys 判为“此插件需要 Windows 10 或更高版本”；UInkManager 是原生 DLL，不受此限制。

---

## 3. 工作原理

插件 ABI `0.2.0` 只提供日志、路径、任务、宿主信息、主栏组件、设置与策略服务，**没有直接读写墨迹或读取 PPT 路径的接口**。UInkManager 通过 Inkeys 自身的数据目录、UInk 格式、恢复会话机制，以及（随行墨迹需要的）PowerPoint 自动化和系统文件对话框实现功能。

### 3.1 观察 Inkeys 实时墨迹

Inkeys 3.1 起把桌面 / 白板 / PPT 墨迹以 UInk 1.1 分页文件写入 `<Inkeys.exe 目录>\Inkeys\Save\Ink\`（`whiteboard\…`、`presentation\<文稿名>_<key 前 8 位>\…`），并在 `session\` 维护当前进程的会话 JSON（`.lock` 存活锁、`.claim` 认领锁）。插件在后台每 2 秒读取一次这些实时墨迹与会话记录（**只读共享**：`FILE_SHARE_READ|WRITE|DELETE`），**从不写入** Inkeys 的墨迹存储目录。

### 3.2 自动保存与恢复

- 自动保存：发现白板或 PPT 实时墨迹更新，就复制到插件自己的 `Data\AutoSave\`：
  - `whiteboard.uink`（白板只保留最新一份）
  - `ppt\<hostId>\ink.uink`（PPT 按文稿各一份；`hostId` 取自 UInk 文件 HeaderExtension 的 `workspaceType=2` 项）
  - `snapshots.txt`（快照清单）、`autosave-floor.bin`（清除快照后的下限时间）
- 自动恢复：每次启动 Inkeys、插件收到启动回调时，在 `Inkeys\Save\Ink\session\` 写入一份恢复登记：`pid` 为 0、`workspace` 为 `"presentation"`、`recoverInk` 为 `true`、`clean` 为 `false`，把白板 / PPT 来源文件登记为未结算内容。若开启“打开白板时默认开启新白板”（`wb-new-on-open`），启动时不会登记白板快照（手动导入的白板仍会登记）。Inkeys 启动后的恢复扫描把它当作“上次未正常结束的会话”认领：白板墨迹静默装入白板；PPT 墨迹进入待取用列表，本次运行中打开同一份文稿（按 `key` 匹配）时由 Inkeys 接管恢复。
- 恢复完成后 Inkeys 会继续写自己的实时墨迹文件，插件在下个周期把新内容覆盖回快照。只要快照还在且开关开启，每次启动都会重新登记；在设置里“清除自动保存的快照”或关闭对应开关即可停止（关闭开关后下次启动不再登记）。

### 3.3 白板保存管理

UInkManager 对白板提供三层控制：

| 设置 | 自动保存白板快照 | 启动时自动恢复白板 | 手动“加载已保存的白板板书” |
| --- | --- | --- | --- |
| `auto-whiteboard` 开、`wb-new-on-open` 关（默认） | 是 | 是（有快照时） | 可用（优先级最高，覆盖快照） |
| `auto-whiteboard` 关、`wb-new-on-open` 关 | 否（已有快照保留） | 否 | 可用 |
| `wb-new-on-open` 开（无论 `auto-whiteboard`） | 取决于 `auto-whiteboard` | 否 | 可用 |

- **关闭白板自动保存**（`auto-whiteboard` 关）：后台不再把白板实时墨迹复制到 `Data\AutoSave\whiteboard.uink`，启动时也不再登记白板快照；已有快照不会被删除，需要时可用“加载已保存的白板板书”找回，或重新打开开关。
- **打开白板时默认开启新白板**（`wb-new-on-open` 开）：启动时跳过白板快照登记（`SeedRestore` 不选白板），首次打开白板就是空白新白板；若“白板自动保存”仍开，新白板仍会被保存到快照，但下一次启动仍不会自动恢复，直到关闭该开关。手动加载登记的白板不受本开关影响（用户显式选择优先）。
- **加载已保存的白板板书**（`load-whiteboard` 按钮）：文件对话框默认定位到 Inkeys 自带白板保存目录 `Inkeys\Save\Ink\whiteboard\<最新日期>\`（没有历史目录时退回“保存位置”），可选择任何白板 `.uink`（Inkeys 自带保存的历史白板、UInkManager 的 `Saved` / `AutoSave` 文件等）。选中后只接受含白板 workspace（`workspaceType=1`）的文件，写入 `Data\pending-imports.json` 的白板项；下次启动 Inkeys 时由恢复扫描装入白板。**加载与其它恢复 / 导入一样在下次启动生效**。同一份 `pending-imports.json` 里的既有 PPT 导入项会保留。
- 边界：ABI `0.2.0` 无法在运行中清空 / 重置当前白板；“打开白板时默认开启新白板”作用于**每次启动 Inkeys 后首次打开白板**。同一次 Inkeys 运行中关闭白板再重新打开，仍由 Inkeys 自身保留当前进程的白板内容。Inkeys 自带的内层白板页写入（`Inkeys\Save\Ink\whiteboard\`）仍按其内置机制进行，本插件不删除这些历史文件；正常退出后 Inkeys 不会自动恢复旧白板，若上次异常退出，其内置“崩溃重启后自动恢复墨迹”（Inkeys 自己的设置 `Application.CrashRecoverInk`）仍可能出现并恢复白板，这与本插件的开关相互独立。

### 3.4 随行墨迹

约定：一份 PPT 文稿 `<目录>\<名称>.pptx`（或 `.ppt` / `.pps` / `.ppsx`）的随行墨迹文件是 **`<目录>\<名称>.uink`**（放在 PPT 同一目录、与 PPT 同名）。一个 PPT 对应一个 `.uink`，不写入其他目录。

**如何知道 PPT 文件路径**：插件在后台通过 COM（`PowerPoint.Application` 的只读自动化属性）查询 PowerPoint 当前放映窗口 / 活动演示文稿的 `FullName`。需要 PowerPoint 正在运行；不启动新的 PowerPoint 实例，不修改演示文稿。拿到完整路径后，按 Inkeys 的 `PresentationKey` 规则计算文稿键（`FNV-1a 64 ×2` over `"path:" + 小写规范化路径`，格式化为 8-4-4-4-12 的 GUID 文本），与 Inkeys 写入 UInk 的 `hostId` / 会话 `key` 对应。识别到的 `(key, PPT 路径)` 记在 `Data\companions.txt`（最多 128 条，最新在后）。

**自动保存随行墨迹**（`companion-auto-save`，默认关）：

1. 每次后台周期（约 2 秒）在需要时（间隔 ≥ 3 秒）查询 PowerPoint 当前文稿；首次识别或切换文稿时更新 `Data\companions.txt`。
2. 用当前 PPT 的键在 Inkeys 实时会话的 `presentations[]` 中找到对应 PPT 的实时墨迹文件（键不一致时退而按 UInk 展示名 / 存储目录名与 PPT 文件名匹配，仅当该文稿已有落盘墨迹）。
3. 把该实时墨迹文件与 PPT 旁的 `<名称>.uink` 比较：内容相同就跳过；不同就“同目录临时文件 → Flush → `MoveFileExW` 替换”原子写入随行文件。尚未落笔、没有实时墨迹文件时不会创建空文件。
4. PowerPoint 关闭后仍保留本次运行中最后一次识别到的 PPT 路径，用于在退出前把最后落盘的墨迹写回随行文件。

**自动加载随行墨迹**（`companion-auto-load`，默认关）：

1. 每次启动 Inkeys、插件启动回调时，读取 `Data\companions.txt`；对每个条目计算 `<目录>\<名称>.uink`，若文件存在、是合法 UInk 且其 `hostId` 与记录的键一致，就把该随行文件作为这份 PPT 的待恢复来源（覆盖自动快照中同一文稿的快照）。
2. 随行文件路径写进本次启动的恢复登记（`session\…json`），由 Inkeys 恢复扫描读取；本次运行中打开该 PPT 时自动加载为批注。
3. 之后 Inkeys 继续写实时墨迹，自动保存快照与自动保存随行墨迹（若开启）再把它同步回来。

**优先级**（SeedRestore 合并恢复登记时）：手动导入的 PPT 墨迹 > 随行墨迹（自动加载） > 自动保存快照；白板：手动导入的白板墨迹 > 自动白板快照。

随行墨迹的固有限制：

- **必须先被识别过一次**：随行自动加载只对 `Data\companions.txt` 里已有的 PPT 生效。如果一份带随行 `.uink` 的 PPT 从未在开启随行墨迹开关时被 PowerPoint 识别过，本次启动不会自动加载它；运行中识别并记录后，**下次启动** Inkeys 才会按随行墨迹加载。自动保存侧不受此限制：首次识别后即可写出随行文件。
- 自动加载只在启动时并入恢复扫描；运行中新识别到的随行文件不能中途加载，需要下次启动。
- 依赖 PowerPoint 的 COM 自动化；未安装 PowerPoint、PowerPoint 未运行或拒绝自动化时，插件无法知道 PPT 路径，只会记录日志并跳过随行功能（退出时用上次记忆的路径除外）。自动保存需要 PowerPoint 与 Inkeys 同时运行。
- 随行文件由插件覆盖写入；PPT 目录只读或无权限时会记录警告并跳过本次保存。
- 多次修改/长时间批注时自动保存随行文件有 2–3 秒级延迟；保存的是 Inkeys 已落盘的墨迹，最后尚未落盘的笔画可能不在这一轮里。

### 3.5 墨迹另存为与导入墨迹

**墨迹另存为**（`save-as`）：

- 点击时在插件工作线程中按 Inkeys 实时会话的 `workspace` 判断当前场景：`presentation` 优先取最近修改的 PPT 实时墨迹，`whiteboard` 取白板实时墨迹；没有实时会话时在实时目录 / 快照中取最新可用者。
- 文件对话框在**独立线程**中弹出（不阻塞插件工作线程），完成后通过宿主任务队列回到插件工作线程执行复制。
- 输出单个 `.uink`：目标目录自动创建；先写 `<目标>.tmp` 再原子替换；若目标路径恰好等于源实时墨迹文件会拒绝，避免破坏 Inkeys 正在写入的文件。
- 结果写入“上次保存”与“墨迹另存为”说明文字，并记录日志。

**导入墨迹**（`import-ink`）：

- 选择 `.uink` 文件后用 `UInkProbe` 只读解析文件头与 HeaderExtension：
  - 含白板 workspace（`workspaceType=1`）→ 登记为待导入白板墨迹；
  - 含 PPT workspace（`workspaceType=2`，带 `hostId`）→ 以 `hostId` 为文稿键登记为待导入 PPT 批注；
  - 同一文件同时含两类 workspace 时两者都登记；文件无效或没有这两类 workspace 时报错。
- 登记写入 `Data\pending-imports.json`。**因为 Inkeys 的恢复扫描只在启动时运行一次，导入的墨迹在下次启动 Inkeys 时生效**：启动时插件把它并入恢复登记（优先级最高，见 §3.3），由 Inkeys 恢复扫描装入白板 / 等待对应 PPT 打开；成功登记后 `pending-imports.json` 被清除。
- PPT 导入文件只按 `hostId`（文稿键）匹配；需要打开与生成该 `.uink` 时相同的 PPT 文件路径（路径决定文稿键），否则 Inkeys 不会接管。白板导入则在下次启动时直接装入白板。
- 当前会话中无法让 Inkeys 直接显示导入内容（ABI 没有墨迹写入 / 导入服务，恢复扫描不在运行期重跑）；按钮说明文字会明确提示“重启 Inkeys 后生效”。

### 3.6 数据文件

`<插件目录>\Data\`（宿主保证存在）：

| 文件 | 说明 |
| --- | --- |
| `AutoSave\whiteboard.uink`、`AutoSave\ppt\<hostId>\ink.uink` | 自动快照 |
| `AutoSave\snapshots.txt` | 快照清单（`#` 注释；`wb=…` / `ppt=…` 行，制表符分隔） |
| `AutoSave\pending-restore.txt` | 尚未被 Inkeys 扫描改写的恢复登记内容；下次启动若内容已变化会被清理 |
| `autosave-floor.bin` | 快照下限时间（8 字节 FILETIME） |
| `companions.txt` | 随行墨迹目录：每行 `key<TAB>PPT 完整路径`，UTF-8 |
| `pending-imports.json` | 待导入 / 待加载登记（白板一项、PPT 按 key 多项；“导入墨迹”和“加载已保存的白板板书”共用），启动登记成功后删除 |
| `Saved\` | 默认的“保存墨迹”输出目录 |

PPT 旁的随行文件 `<PPT 同名>.uink` 位于用户 PPT 目录，不随插件卸载删除。

### 3.7 注意与限制

- **自动保存有延迟**：插件复制的是 Inkeys 已经落盘的墨迹；Inkeys 自身按固定间隔写盘，最后 1–2 秒内尚未落盘的笔画可能不在快照 / 随行文件里。手动保存与另存为同理，导出的是最近一次落盘的墨迹，不是屏幕截图。
- **恢复、自动加载随行墨迹、导入、加载白板只在启动时生效**：开关改动后自动保存（含随行自动保存）与“白板自动保存”立即生效，但“本次启动是否恢复 / 加载 / 导入”已在启动时决定；修改开关不会撤销本次已装入的墨迹。`wb-new-on-open` 从下一次启动开始决定是否自动恢复白板。
- **白板只保留最新一份快照**，PPT 按文稿分别保留；快照会一直保留到被新墨迹覆盖或手动清除。清除后再打开白板 / PPT，只有之后新写的墨迹才会重新产生快照。
- **文稿键匹配**：随行墨迹、PPT 自动恢复与 PPT 导入都依赖 Inkeys 的 `PresentationKey`（由 PPT 完整路径的小写规范化值哈希得到）。如果同一 PPT 被移动 / 改名，键会改变：需在新位置重新识别一次随行墨迹，旧的自动快照不会自动匹配到新路径。若某个 Inkeys 版本改用不同的键规则，随行自动保存仍有按文件名匹配的退路，但恢复登记可能无法被 Inkeys 接管。
- **不处理桌面模式墨迹**：自动保存、随行墨迹与手动导出只覆盖白板与 PPT 批注；另存为在桌面模式下会退回到最新可用的白板或 PPT 墨迹。
- 依赖 Inkeys 内部目录结构与会话 JSON 格式（`Inkeys\Save\Ink`、`session\*.json`）以及 PowerPoint 自动化。Inkeys 升级若改动这套存储、把插件启动回调挪到恢复扫描之后，或 PowerPoint 不再提供 ROT 自动化对象，对应功能需要适配；排查时先看 Inkeys 日志里 `UInkManager` 开头或“随行墨迹 / 导入 / 另存为”相关行。

---

## 4. 从源码构建

### 环境

- Visual Studio 2022（或更新）的“使用 C++ 的桌面开发”工作负载，平台工具集 **v143**，C++20，Windows 10 SDK；
- 目标平台：`Win32`（x86）、`x64`（`ARM64` 配置也已提供，需要安装 ARM64 生成工具）；
- 可选：Inkeys 插件 SDK。设置环境变量 `InkeysPluginSdkPath` 指向 SDK 根目录（其下应有 `build\Inkeys.Plugin.props` 与 `build\Inkeys.Plugin.targets`）。工程会在导入 `Microsoft.Cpp.props` 之后导入 SDK props，在 `Microsoft.Cpp.targets` 之后导入 SDK targets。**没有 SDK 也能构建**：条件导入会跳过，工程直接使用自带的 `src\abi.h`（与宿主 `Plugin\abi.h` 内容一致，未作修改）。

### 构建步骤

1. 用 Visual Studio 打开 `UInkManager.sln`（或 `UInkManager.vcxproj`）。
2. 选择 `Release` + `Win32`，生成；再选择 `Release` + `x64`，生成。
3. 每次 `Release` 构建后，`UInkManagerPackage` 目标会把插件内容与本次架构的 DLL 汇总到 `out\Release\uinkmanager.inkeys\`。两个架构都构建后，该目录即可直接复制到 `Inkeys\Plugin\` 下使用。

命令行等价示例（在“Developer Command Prompt for VS”中，于源码目录执行）：

```bat
msbuild UInkManager.sln /m /p:Configuration=Release /p:Platform=Win32
msbuild UInkManager.sln /m /p:Configuration=Release /p:Platform=x64
```

如果使用 ARM64 生成工具并构建了 `Release|ARM64`，需要手动在 `plugin.json` 的 `entry` 增加 `"arm64": "bin/arm64/UInkManager.dll"`（当前清单只声明了已随包提供的 x86 与 x64，避免宿主在缺少 arm64 DLL 时查找失败）。

### 关键工程设置（Windows 7 兼容）

| 设置 | 值 | 原因 |
| --- | --- | --- |
| 预处理器宏 | `_WIN32_WINNT=0x0601;WINVER=0x0601;NTDDI_VERSION=0x06010000` | 固定 Windows 7 基线；源码 `src\TargetWin7.h` 也在包含任何 Windows 头文件前兜底定义。 |
| 运行库 | Release `/MT`（`MultiThreaded`），Debug `/MTd` | 静态 CRT，目标机无需 VC++ 运行库；Release DLL 只依赖 Win7 SP1 自带系统 DLL。 |
| 链接库 | `user32.lib;comdlg32.lib;ole32.lib;oleaut32.lib` | 文件对话框（comdlg32）、PowerPoint 只读自动化（ole32 / oleaut32）、`GetForegroundWindow`（user32）。 |
| 链接器 | `MinimumRequiredVersion=6.01`、`ModuleDefinitionFile=src\UInkManager.def` | PE 子系统版本 6.01；x86 下通过 `.def` 固定导出名 `InkeysPluginCreate`、`InkeysPluginGetAbiVersion`（不带 `_` 修饰），x64 同样适用。 |
| 同步与线程 | Win32 SRW 锁 + `CONDITION_VARIABLE` + `_beginthreadex` | 不使用 `std::mutex` / `std::condition_variable` / `std::thread`：MSVC 14.52 的 STL 在 x86 目标下会把 `std::mutex` 引入 `GetSystemTimePreciseAsFileTime`（Windows 8 起才有），导致 DLL 在 Windows 7 上无法加载。 |
| 文件 API | 只用 Win7 已有的 `CreateFileW` / `FindFirstFileW` / `MoveFileExW` / `LCMapStringEx` / `CoInitializeEx` / `GetSaveFileNameW` 等 | 不依赖 `std::filesystem` 或 Windows 8+ API。 |

源码文件编码遵循 Inkeys 插件约定：`.h` / `.cpp` 为 UTF-8 带 BOM + CRLF；`.json` / `.md` / `.vcxproj` / `.sln` / `.svg` / `.def` 为 UTF-8 无 BOM + CRLF。

### 源码结构

| 文件 | 职责 |
| --- | --- |
| `src\UInkManager.cpp` | 插件入口与主体：服务查询、设置订阅、主栏组件 `save-ink`、后台线程、手动导出、快照统计、恢复登记、墨迹另存为 / 导入处理、随行墨迹调度。 |
| `src\InkBridge.cpp/.h` | 与 Inkeys 墨迹存储的桥：定位实时墨迹与会话、复制快照、清单与下限时间、恢复登记合并（导入 > 随行 > 快照）、场景识别与另存为复制、随行墨迹目录 / 保存、导入登记。 |
| `src\PowerPointLink.cpp/.h` | 只读 COM 自动化：从运行中的 PowerPoint 取得当前放映 / 活动演示文稿的 `FullName`。 |
| `src\FileDialog.cpp/.h` | 系统“另存为 / 打开”对话框（独立线程调用 `GetSaveFileNameW` / `GetOpenFileNameW`）。 |
| `src\UInkProbe.cpp/.h` | 只读解析 UInk 1.1 文件头与 HeaderExtension（MessagePack 子集），判断白板 / PPT 与 `hostId`。 |
| `src\MiniJson.cpp/.h` | 小型 JSON 读写器，用于读写 Inkeys 实时会话记录、导入登记与恢复登记。 |
| `src\TargetWin7.h` | 固定 Windows 7 基线宏，必须在所有 Windows 头文件之前包含。 |
| `src\abi.h` | 插件 ABI 0.2.0 头文件副本（原样复制自 Inkeys 宿主，未改动）。 |
| `src\UInkManager.def` | x86 导出名定义。 |
| `plugin.json` / `settings.json` / `icon.png` / `icons\save.svg` | 插件清单、设置声明、插件图标与主栏按钮图标。 |
| `LICENSE` | GPL-3.0 许可原文。 |
| `tests\fixtures\*.uink` | 官方 UInk 样例（用于本地验证 UInk 解析、快照与随行墨迹逻辑，不随插件安装包分发）。 |

主栏按钮图标 `icons\save.svg` 为 24×24 单 `<path>`、`fill-rule="evenodd"`、主题占位色 `rgba(10,0,7,0)`（白色向下箭头 + 托盘）；插件图标 `icon.png` 为 256×256 PNG。

---

## 5. 故障排查

- **插件列表里看不到或加载失败**：确认目录名与清单 ID 完全一致（`uinkmanager.inkeys`），`bin\x86\UInkManager.dll` 或 `bin\x64\UInkManager.dll` 存在且与 Inkeys 位数一致，Inkeys 支持插件 ABI `0.2.0`，并查看 Inkeys 日志。若同时保留了旧 `printsaving.inkeys` 目录，请删除旧目录。
- **按钮“保存墨迹”不出现在组件库**：确认已在第三方插件总开关开启后启用本插件并重启；组件页里手动把“保存墨迹”加入主栏。
- **点击“保存墨迹”提示“无墨迹”**：当前没有已落盘的白板或 PPT 墨迹；先书写并稍等片刻，或确认 `Inkeys\Save\Ink` 下存在实时墨迹文件。
- **“墨迹另存为”提示当前没有可另存为的墨迹**：同一原因；刚书写完可稍等 1–2 秒让 Inkeys 落盘后再点。另存为不会覆盖 Inkeys 正在写入的实时墨迹文件，请换一个文件名 / 目录。
- **“导入墨迹”后当前没有变化**：导入在**下次启动 Inkeys** 时才由恢复扫描生效（按钮说明文字会显示“已登记导入…重启 Inkeys 后生效”）；PPT 导入还需打开与生成该文件时路径相同的 PPT（文稿键由路径决定）。检查 `Data\pending-imports.json` 是否已生成 / 是否在下次启动后被消费。
- **自动恢复没有生效**：确认 `Data\AutoSave` 里有快照、对应开关开启、Inkeys 版本带恢复会话机制（重启后 `Inkeys\Save\Ink\session` 下应出现插件写入的登记记录）；关掉开关或清除了快照则不会恢复。若插件启动回调晚于 Inkeys 的恢复扫描，登记也不会被本次启动接管。
- **随行墨迹没有自动保存 / 自动加载**：确认两个开关已打开、PowerPoint 正在运行且放映（或打开了）该文稿；查看日志中“已识别当前 PowerPoint 文稿：…”确认已读到路径，检查 `Data\companions.txt` 是否记录了该 PPT。首次识别到一份新 PPT 后，随行自动加载要到**下次启动**才生效；随行文件必须在 PPT 同目录且同名（`物理课.pptx` → `物理课.uink`）。
- **每次打开白板都还是旧内容 / 想要空白白板**：打开“打开白板时默认开启新白板”（`wb-new-on-open`）后重启 Inkeys；若仍恢复出内容，检查“白板自动保存”是否被用作手动加载、以及是否发生了 Inkeys 内置的崩溃恢复（其行为受 Inkeys 自身设置控制）。
- **关闭白板自动保存后想找回旧白板**：旧快照仍在 `Data\AutoSave\whiteboard.uink`，Inkeys 自带保存的历史白板仍在 `Inkeys\Save\Ink\whiteboard\<日期>\`；用“加载已保存的白板板书”选择对应 `.uink`，重启 Inkeys 后装入白板。
- **“加载已保存的白板板书”提示不是有效的白板墨迹**：所选 `.uink` 不含 `workspaceType=1` 的白板 workspace（例如选成了 PPT 批注或桌面墨迹）；请选择白板保存文件。
- **Windows 7 上提示不是有效的 Win32 应用 / 找不到入口点**：确认使用了与系统位数匹配的 DLL（32 位用 `bin\x86`，64 位用 `bin\x64`）以及支持 Windows 7 的 Inkeys 版本；官方 Release 构建不会导入任何 Windows 8+ 才有的 API。

---

## 6. 开源许可

Copyright (C) 2026 ArcLight

本项目基于 **GNU General Public License v3.0**（`GPL-3.0-only`）开源。你可以依据自由软件基金会发布的 GNU 通用公共许可证第 3 版的条款复制、修改和分发本插件；本插件不提供任何担保，包括适销性或特定用途适用性的默示担保。完整条款见 [LICENSE](LICENSE) 或 <https://www.gnu.org/licenses/gpl-3.0.html>。

- 插件清单 `plugin.json` 的 `license` 字段声明为 `GPL-3.0-only`；
- 插件自有源码文件（`src\*.cpp`、`src\*.h`、`src\UInkManager.def`，以及 `src\abi.h` 之外的工程文件）头部均带 `SPDX-License-Identifier: GPL-3.0-only`；
- `src\abi.h` 为原样复制自 Inkeys 宿主项目的接口头文件，未作修改，其许可归原项目所有；
- 分发修改版或衍生作品时请继续遵循 GPL-3.0 的条款（包括提供对应源码与保留许可声明）。
