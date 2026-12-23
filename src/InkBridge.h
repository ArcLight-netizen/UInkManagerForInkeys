// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 ArcLight
//
// InkBridge：插件与 Inkeys 墨迹存储之间的桥。
//
// Inkeys 3.1 起把桌面、白板与 PPT 的墨迹以 UInk 1.1 分页文件保存在
// <Inkeys.exe 目录> 下的 Inkeys\Save\Ink 目录，并在其中的 session 子目录记录每个进程写过的文件。
// 插件 ABI 0.2.0 没有直接读写墨迹的服务，所以这里只做两件事：
//   * 只读地观察存储：把当前会话的白板 / PPT 墨迹文件复制成插件自己的 UInk 快照（自动保存、手动保存）；
//   * 自动恢复：把快照登记成一份等待 Inkeys 崩溃恢复扫描接管的会话记录，让同一份文稿再次放映时取回批注。
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace printsaving
{
	struct BridgePaths
	{
		std::wstring exeDir;      // Inkeys.exe 所在目录，末尾带反斜杠
		std::wstring saveRoot;    // <exeDir> 下的 Inkeys\Save\Ink 目录，末尾带反斜杠
		std::wstring dataDir;     // 插件数据目录，末尾带反斜杠
		std::wstring snapshotDir; // <dataDir> 下的 AutoSave 目录，末尾带反斜杠
	};

	struct SnapshotPolicy
	{
		bool whiteboard = false;   // 自动保存并恢复白板批注
		bool presentation = false; // 自动保存并恢复 PPT 批注
	};

	// 日志级别与 abi.h 的 INKEYS_LOG_* 一致：1 信息、2 警告、3 错误。
	using LogFn = std::function<void(int level, const std::wstring& message)>;

	struct SnapshotSummary
	{
		bool changed = false;   // 本周期是否写入了新快照
		int whiteboard = 0;     // 现有白板快照数（0 或 1）
		int presentations = 0;  // 现有 PPT 快照数
		int copied = 0;         // 本周期复制的文件数
		std::wstring note;      // 本周期遇到的问题（可为空）
	};

	struct RestoreResult
	{
		bool seeded = false;
		int cleanedStale = 0;   // 清掉的失效注入记录数
		int whiteboard = 0;
		int presentations = 0;
		std::wstring note;
	};

	struct ExportResult
	{
		bool ok = false;
		int whiteboard = 0;
		int presentations = 0;
		std::vector<std::wstring> files; // 写出的 .uink 完整路径
		std::wstring directory;
		std::wstring error;
	};

	BridgePaths MakeBridgePaths(const std::wstring& exeDir, const std::wstring& dataDir);

	// 路径与文本小工具（插件与测试共用）。
	std::wstring JoinPath(const std::wstring& left, const std::wstring& right);
	std::wstring NormalizeDir(const std::wstring& dir);
	std::wstring TrimText(const std::wstring& text);
	std::wstring FormatLocalTime(std::int64_t unixSeconds);

	// 删除上一次注入、且尚未被 Inkeys 改写的恢复记录；返回删除条数。
	int CleanupPendingRestore(const BridgePaths& paths, const LogFn& log);

	// 自动保存：把当前会话里有变化的墨迹文件复制到快照目录。
	SnapshotSummary RunSnapshotCycle(const BridgePaths& paths, const SnapshotPolicy& policy, const LogFn& log);

	// 自动恢复：把最新快照登记为等待接管的会话记录（必须在下一次 Inkeys 启动早期调用）。
	RestoreResult SeedRestore(const BridgePaths& paths, const SnapshotPolicy& policy, const LogFn& log);

	// 清除全部自动快照（不动 Inkeys 的存储）。
	bool ClearSnapshots(const BridgePaths& paths, std::wstring& error);

	// 记下当前时刻：修改时间不晚于它的墨迹文件不再进入自动快照（"清除快照"后调用，
	// 这样清掉旧快照后，只有之后新写的墨迹才会被重新保存）。
	void MarkSnapshotFloor(const BridgePaths& paths);

	// 手动保存：把当前会话的墨迹文件复制到 outputDir，每个场景一个 .uink 文件。
	ExportResult ExportInk(const BridgePaths& paths, const std::wstring& outputDir, const LogFn& log);
}
