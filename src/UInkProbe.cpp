// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 ArcLight
//
#include "TargetWin7.h" // 最先包含：固定 Windows 7 基线

#include "UInkProbe.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cstring>
#include <string_view>

namespace printsaving
{
	namespace
	{
		constexpr std::size_t kMaxProbeBytes = 4u * 1024u * 1024u;
		constexpr std::size_t kMaxDepth = 32;
		constexpr std::size_t kMaxContainerItems = 1000000;
		constexpr std::size_t kMaxStringBytes = 8u * 1024u * 1024u;
		constexpr std::size_t kMaxWorkspaces = 1024;

		std::wstring AsciiToWide(std::string_view text)
		{
			return std::wstring(text.begin(), text.end());
		}

		std::wstring Utf8ToWide(std::string_view text)
		{
			if (text.empty()) return {};
			const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
			if (size <= 0) return AsciiToWide(text);
			std::wstring output(static_cast<std::size_t>(size), L'\0');
			MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), output.data(), size);
			return output;
		}

		// 带边界检查的 MessagePack 游标；越界或编码不合法时置 bad，调用方只需在最后检查。
		struct Cursor
		{
			const std::uint8_t* p = nullptr;
			const std::uint8_t* end = nullptr;
			bool bad = false;

			std::size_t Left() const { return static_cast<std::size_t>(end - p); }
			bool Need(std::size_t count)
			{
				if (bad) return false;
				if (Left() < count) { bad = true; return false; }
				return true;
			}
			std::uint8_t U8()
			{
				if (!Need(1)) return 0;
				return *p++;
			}
			std::uint16_t U16()
			{
				if (!Need(2)) return 0;
				const std::uint16_t value = static_cast<std::uint16_t>((p[0] << 8) | p[1]);
				p += 2;
				return value;
			}
			std::uint32_t U32()
			{
				if (!Need(4)) return 0;
				const std::uint32_t value = (static_cast<std::uint32_t>(p[0]) << 24) |
					(static_cast<std::uint32_t>(p[1]) << 16) | (static_cast<std::uint32_t>(p[2]) << 8) | p[3];
				p += 4;
				return value;
			}
			std::uint64_t U64()
			{
				if (!Need(8)) return 0;
				std::uint64_t value = 0;
				for (int i = 0; i < 8; ++i) value = (value << 8) | p[i];
				p += 8;
				return value;
			}
			bool Skip(std::size_t count)
			{
				if (!Need(count)) return false;
				p += count;
				return true;
			}
		};

		bool ReadArrayHeader(Cursor& c, std::uint32_t& count)
		{
			if (c.bad || !c.Need(1)) return false;
			const std::uint8_t tag = *c.p;
			if ((tag & 0xf0u) == 0x90u)
			{
				++c.p;
				count = tag & 0x0fu;
				return true;
			}
			if (tag == 0xdcu)
			{
				++c.p;
				count = c.U16();
				return !c.bad;
			}
			if (tag == 0xddu)
			{
				++c.p;
				count = c.U32();
				return !c.bad;
			}
			c.bad = true;
			return false;
		}

		bool ReadMapHeader(Cursor& c, std::uint32_t& count)
		{
			if (c.bad || !c.Need(1)) return false;
			const std::uint8_t tag = *c.p;
			if ((tag & 0xf0u) == 0x80u)
			{
				++c.p;
				count = tag & 0x0fu;
				return true;
			}
			if (tag == 0xdeu)
			{
				++c.p;
				count = c.U16();
				return !c.bad;
			}
			if (tag == 0xdfu)
			{
				++c.p;
				count = c.U32();
				return !c.bad;
			}
			c.bad = true;
			return false;
		}

		bool ReadString(Cursor& c, std::string& out)
		{
			out.clear();
			if (c.bad || !c.Need(1)) return false;
			const std::uint8_t tag = *c.p;
			std::uint32_t length = 0;
			if ((tag & 0xe0u) == 0xa0u)
			{
				++c.p;
				length = tag & 0x1fu;
			}
			else if (tag == 0xd9u)
			{
				++c.p;
				length = c.U8();
			}
			else if (tag == 0xdau)
			{
				++c.p;
				length = c.U16();
			}
			else if (tag == 0xdbu)
			{
				++c.p;
				length = c.U32();
			}
			else
			{
				c.bad = true;
				return false;
			}
			if (c.bad || length > kMaxStringBytes || !c.Need(length)) return false;
			out.assign(reinterpret_cast<const char*>(c.p), length);
			c.p += length;
			return true;
		}

		// 接受所有 MessagePack 整数编码。无符号值超出 int64 时返回 false。
		bool ReadInt(Cursor& c, std::int64_t& value)
		{
			if (c.bad || !c.Need(1)) return false;
			const std::uint8_t tag = *c.p;
			if (tag <= 0x7fu) { ++c.p; value = tag; return true; }
			if (tag >= 0xe0u) { ++c.p; value = static_cast<std::int8_t>(tag); return true; }
			switch (tag)
			{
			case 0xccu: ++c.p; value = c.U8(); return !c.bad;
			case 0xcdu: ++c.p; value = c.U16(); return !c.bad;
			case 0xceu: ++c.p; value = c.U32(); return !c.bad;
			case 0xcfu:
			{
				++c.p;
				const std::uint64_t raw = c.U64();
				if (c.bad || raw > 0x7fffffffffffffffull) { c.bad = true; return false; }
				value = static_cast<std::int64_t>(raw);
				return true;
			}
			case 0xd0u: ++c.p; value = static_cast<std::int8_t>(c.U8()); return !c.bad;
			case 0xd1u: ++c.p; value = static_cast<std::int16_t>(c.U16()); return !c.bad;
			case 0xd2u: ++c.p; value = static_cast<std::int32_t>(c.U32()); return !c.bad;
			case 0xd3u: ++c.p; value = static_cast<std::int64_t>(c.U64()); return !c.bad;
			default: c.bad = true; return false;
			}
		}

		std::size_t ReadLength(Cursor& c, std::uint8_t tag)
		{
			switch (tag)
			{
			case 0xc4u: ++c.p; return c.U8();
			case 0xc5u: ++c.p; return c.U16();
			case 0xc6u: ++c.p; return c.U32();
			default: c.bad = true; return 0;
			}
		}

		bool SkipValue(Cursor& c, std::size_t depth);

		bool SkipItems(Cursor& c, std::uint64_t count, std::size_t depth, bool map)
		{
			if (count > kMaxContainerItems) { c.bad = true; return false; }
			const std::uint64_t iterations = map ? count * 2 : count;
			for (std::uint64_t i = 0; i < iterations; ++i)
				if (!SkipValue(c, depth + 1)) return false;
			return true;
		}

		bool SkipValue(Cursor& c, std::size_t depth)
		{
			if (c.bad || depth > kMaxDepth || !c.Need(1)) { c.bad = true; return false; }
			const std::uint8_t tag = *c.p;
			if (tag <= 0x7fu || tag >= 0xe0u) { ++c.p; return true; }
			if ((tag & 0xe0u) == 0xa0u) { const std::size_t n = tag & 0x1fu; ++c.p; return c.Skip(n); }
			if ((tag & 0xf0u) == 0x90u)
			{
				++c.p;
				const std::uint32_t n = tag & 0x0fu;
				return SkipItems(c, n, depth, false);
			}
			if ((tag & 0xf0u) == 0x80u)
			{
				++c.p;
				const std::uint32_t n = tag & 0x0fu;
				return SkipItems(c, n, depth, true);
			}
			switch (tag)
			{
			case 0xc0u: case 0xc2u: case 0xc3u: ++c.p; return true; // nil / false / true
			case 0xc4u: case 0xc5u: case 0xc6u:
			{
				const std::size_t n = ReadLength(c, tag);
				return !c.bad && c.Skip(n);
			}
			case 0xc7u: ++c.p; { const std::size_t n = c.U8(); return !c.bad && c.Skip(static_cast<std::size_t>(n) + 1); }
			case 0xc8u: ++c.p; { const std::size_t n = c.U16(); return !c.bad && c.Skip(n + 1); }
			case 0xc9u: ++c.p; { const std::size_t n = c.U32(); return !c.bad && c.Skip(n + 1); }
			case 0xcau: ++c.p; return c.Skip(4);
			case 0xcbu: ++c.p; return c.Skip(8);
			case 0xccu: case 0xd0u: ++c.p; return c.Skip(1);
			case 0xcdu: case 0xd1u: ++c.p; return c.Skip(2);
			case 0xceu: case 0xd2u: ++c.p; return c.Skip(4);
			case 0xcfu: case 0xd3u: ++c.p; return c.Skip(8);
			case 0xd4u: case 0xd5u: case 0xd6u: case 0xd7u:
			case 0xd8u:
			{
				const std::size_t payload = static_cast<std::size_t>(1u) << (tag - 0xd4u);
				++c.p;
				return c.Skip(1 + payload); // 类型字节 + 负载
			}
			case 0xd9u: { ++c.p; const std::size_t n = c.U8(); return !c.bad && c.Skip(n); }
			case 0xdau: { ++c.p; const std::size_t n = c.U16(); return !c.bad && c.Skip(n); }
			case 0xdbu: { ++c.p; const std::size_t n = c.U32(); return !c.bad && c.Skip(n); }
			case 0xdcu: ++c.p; { const std::uint32_t n = c.U16(); return !c.bad && SkipItems(c, n, depth, false); }
			case 0xddu: ++c.p; { const std::uint32_t n = c.U32(); return !c.bad && SkipItems(c, n, depth, false); }
			case 0xdeu: ++c.p; { const std::uint32_t n = c.U16(); return !c.bad && SkipItems(c, n, depth, true); }
			case 0xdfu: ++c.p; { const std::uint32_t n = c.U32(); return !c.bad && SkipItems(c, n, depth, true); }
			default: c.bad = true; return false;
			}
		}

		bool ParseWorkspaces(Cursor& c, std::vector<UInkWorkspace>& out)
		{
			std::uint32_t count = 0;
			if (!ReadArrayHeader(c, count)) return false;
			if (count > kMaxWorkspaces) { c.bad = true; return false; }
			for (std::uint32_t i = 0; i < count; ++i)
			{
				std::uint32_t fields = 0;
				if (!ReadMapHeader(c, fields) || fields > 4096) { c.bad = true; return false; }
				UInkWorkspace workspace;
				for (std::uint32_t f = 0; f < fields; ++f)
				{
					std::string key;
					if (!ReadString(c, key)) return false;
					if (key == "guid") { std::string v; if (!ReadString(c, v)) return false; workspace.guid = Utf8ToWide(v); }
					else if (key == "workspaceType") { if (!ReadInt(c, workspace.workspaceType)) return false; }
					else if (key == "name") { std::string v; if (!ReadString(c, v)) return false; workspace.name = Utf8ToWide(v); }
					else if (key == "hostId") { std::string v; if (!ReadString(c, v)) return false; workspace.hasHostId = true; workspace.hostId = Utf8ToWide(v); }
					else if (key == "currentPageIndex")
					{
						std::int64_t v = 0;
						if (!ReadInt(c, v) || v < 0 || v > 0xffffffffll) { c.bad = true; return false; }
						workspace.hasCurrentPageIndex = true;
						workspace.currentPageIndex = static_cast<std::uint32_t>(v);
					}
					else if (!SkipValue(c, 4)) return false;
				}
				out.push_back(std::move(workspace));
			}
			return !c.bad;
		}

		// 尝试解析紧跟在 Header 后面的 Header Extension。不是扩展块时返回 false 且不改动 info。
		bool ParseHeaderExtension(Cursor& c, std::vector<UInkWorkspace>& workspaces)
		{
			Cursor probe = c;
			std::uint32_t entries = 0;
			if (!ReadMapHeader(probe, entries)) return false;
			if (entries > 4096) return false;
			bool sawType = false;
			bool isExtension = false;
			std::vector<UInkWorkspace> parsed;
			for (std::uint32_t i = 0; i < entries; ++i)
			{
				std::string key;
				if (!ReadString(probe, key)) return false;
				if (key == "type")
				{
					std::int64_t type = -1;
					if (!ReadInt(probe, type)) return false;
					sawType = true;
					isExtension = type == 1;
				}
				else if (key == "workspaces")
				{
					if (!ParseWorkspaces(probe, parsed)) return false;
				}
				else if (!SkipValue(probe, 2)) return false;
			}
			if (probe.bad || !sawType || !isExtension) return false;
			workspaces = std::move(parsed);
			c = probe;
			return true;
		}
	}

	UInkInfo ProbeUInkBytes(const std::uint8_t* data, std::size_t size)
	{
		UInkInfo info;
		if (!data || size == 0)
		{
			info.note = L"文件为空";
			return info;
		}
		Cursor c{ data, data + size, false };
		std::uint32_t headerCount = 0;
		if (!ReadArrayHeader(c, headerCount) || headerCount != 7)
		{
			info.note = L"开头不是长度 7 的 Header 数组";
			return info;
		}
		std::int64_t type = -1;
		std::int64_t version = 0;
		std::string guid;
		if (!ReadInt(c, type) || type != 0)
		{
			info.note = L"Header.type 不是 0";
			return info;
		}
		if (!ReadInt(c, version) || version < 10 || version > 19)
		{
			info.note = L"不支持的 UInk 版本";
			return info;
		}
		if (!ReadString(c, guid) || guid.size() != 36)
		{
			info.note = L"Header.guid 不是 36 字符的 UUID";
			return info;
		}
		for (int i = 0; i < 4; ++i)
		{
			if (!SkipValue(c, 1))
			{
				info.note = L"Header 字段不完整";
				return info;
			}
		}
		info.ok = true;
		info.version = static_cast<std::uint16_t>(version);
		info.fileGuid = AsciiToWide(guid);

		if (c.p < c.end)
		{
			std::vector<UInkWorkspace> workspaces;
			Cursor next = c;
			if (ParseHeaderExtension(next, workspaces))
			{
				info.hasExtension = true;
				info.workspaces = std::move(workspaces);
				c = next;
			}
		}
		return info;
	}

	UInkInfo ProbeUInkFile(const std::wstring& path)
	{
		UInkInfo info;
		const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ,
			FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
			FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
		if (file == INVALID_HANDLE_VALUE)
		{
			info.note = L"无法打开文件（Win32 错误 " + std::to_wstring(GetLastError()) + L"）";
			return info;
		}
		LARGE_INTEGER size{};
		if (!GetFileSizeEx(file, &size) || size.QuadPart <= 0)
		{
			CloseHandle(file);
			info.note = L"文件为空或无法取得大小";
			return info;
		}
		const std::size_t want = static_cast<std::size_t>(
			(std::min)(static_cast<std::uint64_t>(size.QuadPart), static_cast<std::uint64_t>(kMaxProbeBytes)));
		std::vector<std::uint8_t> buffer(want);
		std::size_t total = 0;
		while (total < want)
		{
			const DWORD chunk = static_cast<DWORD>((std::min)(want - total, static_cast<std::size_t>(1u << 20)));
			DWORD read = 0;
			if (!ReadFile(file, buffer.data() + total, chunk, &read, nullptr))
			{
				CloseHandle(file);
				info.note = L"读取文件失败（Win32 错误 " + std::to_wstring(GetLastError()) + L"）";
				return info;
			}
			if (read == 0) break;
			total += read;
		}
		CloseHandle(file);
		return ProbeUInkBytes(buffer.data(), total);
	}

	const wchar_t* UInkSceneName(const UInkInfo& info)
	{
		if (!info.ok || !info.hasExtension) return L"other";
		for (const auto& workspace : info.workspaces)
			if (workspace.workspaceType == 1) return L"whiteboard";
		for (const auto& workspace : info.workspaces)
			if (workspace.workspaceType == 2) return L"presentation";
		return L"other";
	}
}
