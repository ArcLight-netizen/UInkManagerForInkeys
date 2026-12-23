// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 ArcLight
//
// UInkProbe：只读取 UInk 1.1 文件开头的 Header 与 Header Extension，用来判断
// 场景（白板 / PPT）与 PPT 的稳定标识 hostId。不修改文件，也不解析整份墨迹。
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace printsaving
{
	struct UInkWorkspace
	{
		std::wstring guid;
		std::int64_t workspaceType = -1; // 0 屏幕批注、1 白板、2 PPT
		std::wstring name;
		bool hasHostId = false;
		std::wstring hostId;
		bool hasCurrentPageIndex = false;
		std::uint32_t currentPageIndex = 0;
	};

	struct UInkInfo
	{
		bool ok = false;             // Header 合法（UInk 1.1：array(7)、type=0、version 10..19）
		std::uint16_t version = 0;   // Header.version
		std::wstring fileGuid;       // Header.guid
		bool hasExtension = false;   // 存在合法的 Header Extension
		std::vector<UInkWorkspace> workspaces;
		std::wstring note;           // 失败或降级原因，供日志使用
	};

	UInkInfo ProbeUInkFile(const std::wstring& path);
	UInkInfo ProbeUInkBytes(const std::uint8_t* data, std::size_t size);

	// 返回 "whiteboard"、"presentation" 或 "other"。
	const wchar_t* UInkSceneName(const UInkInfo& info);
}
