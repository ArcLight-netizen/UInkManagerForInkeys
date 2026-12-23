// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 ArcLight
//
#include "TargetWin7.h" // 最先包含：固定 Windows 7 基线

#include "InkBridge.h"

#include "MiniJson.h"
#include "UInkProbe.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cwctype>
#include <string_view>
#include <utility>

namespace printsaving
{
	namespace
	{
		// ------------------------------------------------------------------
		// 文本与时间
		// ------------------------------------------------------------------
		std::string WideToUtf8(std::wstring_view text)
		{
			if (text.empty()) return {};
			const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
			if (size <= 0) return {};
			std::string out(static_cast<std::size_t>(size), '\0');
			WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size, nullptr, nullptr);
			return out;
		}

		std::wstring Utf8ToWide(std::string_view text)
		{
			if (text.empty()) return {};
			const int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
			if (size <= 0) return std::wstring(text.begin(), text.end());
			std::wstring out(static_cast<std::size_t>(size), L'\0');
			MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), size);
			return out;
		}

		bool EqualsNoCase(const std::wstring& left, const std::wstring& right)
		{
			return CompareStringOrdinal(left.c_str(), static_cast<int>(left.size()), right.c_str(),
				static_cast<int>(right.size()), TRUE) == CSTR_EQUAL;
		}

		std::wstring LastWin32ErrorText(DWORD error)
		{
			wchar_t* buffer = nullptr;
			const DWORD length = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
				FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, error, 0, reinterpret_cast<wchar_t*>(&buffer), 0, nullptr);
			std::wstring text = length && buffer ? std::wstring(buffer, length) : L"Win32 错误 " + std::to_wstring(error);
			if (buffer) LocalFree(buffer);
			while (!text.empty() && (text.back() == L'\r' || text.back() == L'\n' || text.back() == L' ' || text.back() == L'.'))
				text.pop_back();
			return text;
		}

		std::uint64_t FileTimeToU64(const FILETIME& time)
		{
			return (static_cast<std::uint64_t>(time.dwHighDateTime) << 32) | time.dwLowDateTime;
		}

		std::uint64_t NowFileTime()
		{
			FILETIME time{};
			GetSystemTimeAsFileTime(&time);
			return FileTimeToU64(time);
		}

		std::int64_t NowUnix()
		{
			return static_cast<std::int64_t>((NowFileTime() - 116444736000000000ull) / 10000000ull);
		}

		std::wstring Pad(std::uint32_t value, int width)
		{
			std::wstring text = std::to_wstring(value);
			while (static_cast<int>(text.size()) < width) text.insert(text.begin(), L'0');
			return text;
		}

		std::wstring FormatLocalTime(std::int64_t unixSeconds)
		{
			if (unixSeconds <= 0) return L"-";
			const std::uint64_t fileTime = static_cast<std::uint64_t>(unixSeconds) * 10000000ull + 116444736000000000ull;
			FILETIME utc{ static_cast<DWORD>(fileTime >> 32), static_cast<DWORD>(fileTime & 0xffffffffull) };
			FILETIME local{};
			SYSTEMTIME st{};
			if (!FileTimeToLocalFileTime(&utc, &local) || !FileTimeToSystemTime(&local, &st)) return L"-";
			return std::to_wstring(st.wYear) + L"-" + Pad(st.wMonth, 2) + L"-" + Pad(st.wDay, 2) + L" " +
				Pad(st.wHour, 2) + L":" + Pad(st.wMinute, 2) + L":" + Pad(st.wSecond, 2);
		}

		std::wstring NowStamp()
		{
			SYSTEMTIME st{};
			GetLocalTime(&st);
			return std::to_wstring(st.wYear) + Pad(st.wMonth, 2) + Pad(st.wDay, 2) + L"-" +
				Pad(st.wHour, 2) + Pad(st.wMinute, 2) + Pad(st.wSecond, 2);
		}

		std::wstring NowStampMs()
		{
			SYSTEMTIME st{};
			GetLocalTime(&st);
			return std::to_wstring(st.wYear) + Pad(st.wMonth, 2) + Pad(st.wDay, 2) + L"-" +
				Pad(st.wHour, 2) + Pad(st.wMinute, 2) + Pad(st.wSecond, 2) + Pad(st.wMilliseconds, 3);
		}

		std::wstring NowIsoLocal()
		{
			SYSTEMTIME st{};
			GetLocalTime(&st);
			return std::to_wstring(st.wYear) + L"-" + Pad(st.wMonth, 2) + L"-" + Pad(st.wDay, 2) + L"T" +
				Pad(st.wHour, 2) + L":" + Pad(st.wMinute, 2) + L":" + Pad(st.wSecond, 2) + L"." + Pad(st.wMilliseconds, 3);
		}

		// ------------------------------------------------------------------
		// 路径与文件
		// ------------------------------------------------------------------
		bool FileExists(const std::wstring& path)
		{
			const DWORD attributes = GetFileAttributesW(path.c_str());
			return attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY);
		}

		bool DirExists(const std::wstring& path)
		{
			const DWORD attributes = GetFileAttributesW(path.c_str());
			return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
		}

		bool StatFile(const std::wstring& path, std::uint64_t& mtime, std::uint64_t& size)
		{
			WIN32_FILE_ATTRIBUTE_DATA data{};
			if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) return false;
			if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return false;
			mtime = FileTimeToU64(data.ftLastWriteTime);
			size = (static_cast<std::uint64_t>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
			return true;
		}

		bool EnsureDirTree(const std::wstring& path)
		{
			if (path.empty()) return false;
			std::wstring normalized = path;
			for (auto& ch : normalized) if (ch == L'/') ch = L'\\';
			while (normalized.size() > 3 && normalized.back() == L'\\') normalized.pop_back();
			for (std::size_t position = 0; ; )
			{
				position = normalized.find_first_of(L"\\/", position + 1);
				const std::wstring part = normalized.substr(0, position);
				if (!part.empty() && part.back() != L':')
				{
					if (!CreateDirectoryW(part.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
						return false;
				}
				if (position == std::wstring::npos) break;
			}
			return DirExists(normalized);
		}

		bool ReadWholeFile(const std::wstring& path, std::size_t maxBytes, std::string& out)
		{
			out.clear();
			const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ,
				FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
				FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
			if (file == INVALID_HANDLE_VALUE) return false;
			LARGE_INTEGER size{};
			bool ok = GetFileSizeEx(file, &size) && size.QuadPart >= 0 &&
				static_cast<std::uint64_t>(size.QuadPart) <= maxBytes;
			if (ok && size.QuadPart > 0)
			{
				out.resize(static_cast<std::size_t>(size.QuadPart));
				std::size_t total = 0;
				while (total < out.size())
				{
					DWORD read = 0;
					const DWORD chunk = static_cast<DWORD>((std::min)(out.size() - total, static_cast<std::size_t>(1u << 20)));
					if (!ReadFile(file, out.data() + total, chunk, &read, nullptr) || read == 0) { ok = false; break; }
					total += read;
				}
				if (ok && total != out.size()) ok = false;
			}
			CloseHandle(file);
			if (!ok) out.clear();
			return ok;
		}

		bool WriteFileAtomic(const std::wstring& path, const void* data, std::size_t size)
		{
			const std::wstring temporary = path + L".tmp";
			const HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
				FILE_ATTRIBUTE_NORMAL, nullptr);
			if (file == INVALID_HANDLE_VALUE) return false;
			DWORD written = 0;
			const bool ok = size == 0 || (WriteFile(file, data, static_cast<DWORD>(size), &written, nullptr) && written == size);
			const bool flushed = ok && FlushFileBuffers(file);
			CloseHandle(file);
			if (!flushed)
			{
				DeleteFileW(temporary.c_str());
				return false;
			}
			if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
			{
				DeleteFileW(temporary.c_str());
				return false;
			}
			return true;
		}

		bool WriteTextFile(const std::wstring& path, const std::string& text)
		{
			return WriteFileAtomic(path, text.data(), text.size());
		}

		// 共享读复制：Inkeys 以“共享读、不共享写”持有写入器，所以这里必须同时共享写与删除，
		// 否则会让 Inkeys 自己的下一次写入失败。先写 .tmp 再整体替换，绝不留下半截目标文件。
		DWORD CopyFileReadShared(const std::wstring& source, const std::wstring& destination)
		{
			const HANDLE input = CreateFileW(source.c_str(), GENERIC_READ,
				FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
				FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
			if (input == INVALID_HANDLE_VALUE) return GetLastError();
			const std::wstring temporary = destination + L".tmp";
			const HANDLE output = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
				FILE_ATTRIBUTE_NORMAL, nullptr);
			if (output == INVALID_HANDLE_VALUE)
			{
				const DWORD error = GetLastError();
				CloseHandle(input);
				return error;
			}
			DWORD error = 0;
			std::vector<char> buffer(256u * 1024u);
			for (;;)
			{
				DWORD read = 0;
				if (!ReadFile(input, buffer.data(), static_cast<DWORD>(buffer.size()), &read, nullptr)) { error = GetLastError(); break; }
				if (read == 0) break;
				DWORD offset = 0;
				while (offset < read)
				{
					DWORD written = 0;
					if (!WriteFile(output, buffer.data() + offset, read - offset, &written, nullptr) || written == 0)
					{
						error = GetLastError();
						break;
					}
					offset += written;
				}
				if (error) break;
			}
			if (!error && !FlushFileBuffers(output)) error = GetLastError();
			CloseHandle(output);
			CloseHandle(input);
			if (!error && !MoveFileExW(temporary.c_str(), destination.c_str(), MOVEFILE_REPLACE_EXISTING))
				error = GetLastError();
			if (error) DeleteFileW(temporary.c_str());
			return error;
		}

		bool DeleteTree(const std::wstring& dir)
		{
			if (!DirExists(dir)) return true;
			WIN32_FIND_DATAW entry{};
			const HANDLE listing = FindFirstFileW((dir + L"\\*").c_str(), &entry);
			if (listing == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND;
			bool ok = true;
			do
			{
				const std::wstring name = entry.cFileName;
				if (name == L"." || name == L"..") continue;
				const std::wstring child = dir + L"\\" + name;
				if (entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
				{
					if (!DeleteTree(child)) ok = false;
				}
				else if (!DeleteFileW(child.c_str()) && GetLastError() != ERROR_FILE_NOT_FOUND) ok = false;
			} while (FindNextFileW(listing, &entry));
			FindClose(listing);
			if (!RemoveDirectoryW(dir.c_str()) && GetLastError() != ERROR_PATH_NOT_FOUND && GetLastError() != ERROR_FILE_NOT_FOUND) ok = false;
			return ok;
		}

		// 列出 dir 下的直接子目录名。
		void ListSubDirectories(const std::wstring& dir, std::vector<std::wstring>& names)
		{
			names.clear();
			WIN32_FIND_DATAW entry{};
			const HANDLE listing = FindFirstFileW((dir + L"\\*").c_str(), &entry);
			if (listing == INVALID_HANDLE_VALUE) return;
			do
			{
				if (!(entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
				const std::wstring name = entry.cFileName;
				if (name == L"." || name == L"..") continue;
				names.push_back(name);
			} while (FindNextFileW(listing, &entry));
			FindClose(listing);
		}

		struct FileStat
		{
			std::wstring path;
			std::wstring dirName;
			std::uint64_t mtime = 0;
			std::uint64_t size = 0;
		};

		bool IsNewer(const FileStat& candidate, const FileStat& current)
		{
			if (candidate.mtime != current.mtime) return candidate.mtime > current.mtime;
			return candidate.path > current.path;
		}

		// 在 dir 的直接子文件中找最新的 *.uink。
		bool FindNewestUInkInDir(const std::wstring& dir, FileStat& best)
		{
			bool found = false;
			WIN32_FIND_DATAW entry{};
			const HANDLE listing = FindFirstFileW((dir + L"\\*.uink").c_str(), &entry);
			if (listing == INVALID_HANDLE_VALUE) return false;
			do
			{
				if (entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
				FileStat candidate;
				candidate.path = dir + L"\\" + entry.cFileName;
				candidate.mtime = FileTimeToU64(entry.ftLastWriteTime);
				candidate.size = (static_cast<std::uint64_t>(entry.nFileSizeHigh) << 32) | entry.nFileSizeLow;
				if (!found || IsNewer(candidate, best))
				{
					best = candidate;
					found = true;
				}
			} while (FindNextFileW(listing, &entry));
			FindClose(listing);
			return found;
		}

		// 在 parentDir 的一层子目录里各找最新的 *.uink，再取全局最新。
		bool FindNewestUInkUnder(const std::wstring& parentDir, FileStat& best)
		{
			std::vector<std::wstring> subdirs;
			ListSubDirectories(parentDir, subdirs);
			bool found = false;
			for (const auto& sub : subdirs)
			{
				FileStat candidate;
				if (!FindNewestUInkInDir(parentDir + L"\\" + sub, candidate)) continue;
				candidate.dirName = sub;
				if (!found || IsNewer(candidate, best))
				{
					best = candidate;
					found = true;
				}
			}
			return found;
		}

		std::wstring ParentDirName(const std::wstring& path)
		{
			const std::size_t last = path.find_last_of(L"\\/");
			if (last == std::wstring::npos || last == 0) return {};
			const std::size_t previous = path.find_last_of(L"\\/", last - 1);
			if (previous == std::wstring::npos) return path.substr(0, last);
			return path.substr(previous + 1, last - previous - 1);
		}

		std::wstring FileNameOf(const std::wstring& path)
		{
			const std::size_t last = path.find_last_of(L"\\/");
			return last == std::wstring::npos ? path : path.substr(last + 1);
		}

		// 去掉展示名里不能作文件名的字符；保留中文等 Unicode 字符。
		std::wstring SanitizeFileStem(const std::wstring& text, std::size_t maxLength)
		{
			std::wstring out;
			for (const wchar_t ch : text)
			{
				if (ch < 0x20 || ch == 0x7f) continue;
				if (ch == L'<' || ch == L'>' || ch == L':' || ch == L'"' || ch == L'/' || ch == L'\\' ||
					ch == L'|' || ch == L'?' || ch == L'*' || ch == L'\t')
					out.push_back(L'_');
				else out.push_back(ch);
				if (out.size() >= maxLength) break;
			}
			while (!out.empty() && (out.back() == L' ' || out.back() == L'.')) out.pop_back();
			while (!out.empty() && (out.front() == L' ' || out.front() == L'.')) out.erase(out.begin());
			if (out.empty()) out = L"ink";
			return out;
		}

		// 只保留 [A-Za-z0-9_-]，用于快照目录与文件名。
		std::wstring SafeAsciiToken(const std::wstring& text, std::size_t maxLength)
		{
			std::wstring out;
			for (const wchar_t ch : text)
			{
				if ((ch >= L'a' && ch <= L'z') || (ch >= L'A' && ch <= L'Z') || (ch >= L'0' && ch <= L'9') || ch == L'-' || ch == L'_')
					out.push_back(ch);
				else out.push_back(L'_');
				if (out.size() >= maxLength) break;
			}
			if (out.empty()) out = L"ink";
			return out;
		}

		// 从 "第三章 力_7b58e2a1" 这类目录名里还原展示名（去掉末尾 "_<key 前 8 位>"）。
		std::wstring DisplayNameFromDir(const std::wstring& dirName)
		{
			if (dirName.size() > 9 && dirName[dirName.size() - 9] == L'_')
				return dirName.substr(0, dirName.size() - 9);
			return dirName;
		}

		std::wstring UniquePath(const std::wstring& dir, const std::wstring& stem, const std::wstring& extension)
		{
			std::wstring base = NormalizeDir(dir);
			std::wstring candidate = base + stem + extension;
			for (int index = 2; index < 1000 && FileExists(candidate); ++index)
				candidate = base + stem + L"_" + std::to_wstring(index) + extension;
			return candidate;
		}

		// "清除快照"时刻：修改时间不晚于它的源文件不进入快照。
		std::uint64_t LoadSnapshotFloor(const BridgePaths& paths)
		{
			const std::wstring path = paths.dataDir + L"autosave-floor.bin";
			const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ,
				FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
			if (file == INVALID_HANDLE_VALUE) return 0;
			std::uint64_t floor = 0;
			DWORD read = 0;
			const bool ok = ReadFile(file, &floor, sizeof(floor), &read, nullptr) && read == sizeof(floor);
			CloseHandle(file);
			return ok ? floor : 0;
		}

		// ------------------------------------------------------------------
		// 清单（snapshots.txt）
		// ------------------------------------------------------------------
		struct WbSnapshot
		{
			bool present = false;
			std::wstring snapshot; // 相对 snapshotDir
			std::wstring source;
			std::uint64_t mtime = 0;
			std::uint64_t size = 0;
			std::uint64_t time = 0;
			std::int64_t pageIndex = -1;
		};

		struct PptSnapshot
		{
			std::wstring key;
			std::wstring snapshot; // 相对 snapshotDir
			std::wstring source;
			std::uint64_t mtime = 0;
			std::uint64_t size = 0;
			std::uint64_t time = 0;
			std::wstring dirName;
			std::wstring displayName;
		};

		struct Manifest
		{
			WbSnapshot wb;
			std::vector<PptSnapshot> ppts;
			const PptSnapshot* Find(const std::wstring& key) const
			{
				for (const auto& item : ppts) if (item.key == key) return &item;
				return nullptr;
			}
			PptSnapshot* Find(const std::wstring& key)
			{
				for (auto& item : ppts) if (item.key == key) return &item;
				return nullptr;
			}
		};

		std::wstring CleanField(std::wstring text)
		{
			for (auto& ch : text) if (ch == L'\t' || ch == L'\r' || ch == L'\n') ch = L' ';
			return text;
		}

		std::vector<std::wstring> SplitTabs(const std::wstring& line)
		{
			std::vector<std::wstring> fields;
			std::size_t start = 0;
			for (;;)
			{
				const std::size_t tab = line.find(L'\t', start);
				if (tab == std::wstring::npos) { fields.push_back(line.substr(start)); break; }
				fields.push_back(line.substr(start, tab - start));
				start = tab + 1;
			}
			return fields;
		}

		std::uint64_t ParseU64(const std::wstring& text)
		{
			wchar_t* end = nullptr;
			const unsigned long long value = wcstoull(text.c_str(), &end, 10);
			return end && *end == L'\0' ? static_cast<std::uint64_t>(value) : 0;
		}

		std::int64_t ParseI64(const std::wstring& text)
		{
			wchar_t* end = nullptr;
			const long long value = wcstoll(text.c_str(), &end, 10);
			return end && *end == L'\0' ? static_cast<std::int64_t>(value) : -1;
		}

		Manifest LoadManifest(const BridgePaths& paths)
		{
			Manifest manifest;
			std::string raw;
			if (!ReadWholeFile(paths.snapshotDir + L"snapshots.txt", 16u * 1024u * 1024u, raw)) return manifest;
			const std::wstring text = Utf8ToWide(raw);
			std::size_t start = 0;
			while (start <= text.size())
			{
				std::size_t end = text.find(L'\n', start);
				if (end == std::wstring::npos) end = text.size();
				std::wstring line = text.substr(start, end - start);
				if (!line.empty() && line.back() == L'\r') line.pop_back();
				start = end + 1;
				if (line.empty() || line[0] == L'#') continue;
				const std::size_t eq = line.find(L'=');
				if (eq == std::wstring::npos) continue;
				const std::wstring kind = line.substr(0, eq);
				const auto fields = SplitTabs(line.substr(eq + 1));
				if (kind == L"wb" && fields.size() >= 8 && fields[0] == L"1")
				{
					manifest.wb.present = true;
					manifest.wb.snapshot = fields[1];
					manifest.wb.source = fields[2];
					manifest.wb.mtime = ParseU64(fields[3]);
					manifest.wb.size = ParseU64(fields[4]);
					manifest.wb.time = ParseU64(fields[5]);
					manifest.wb.pageIndex = ParseI64(fields[6]);
				}
				else if (kind == L"ppt" && fields.size() >= 8)
				{
					PptSnapshot item;
					item.key = fields[0];
					item.snapshot = fields[1];
					item.source = fields[2];
					item.mtime = ParseU64(fields[3]);
					item.size = ParseU64(fields[4]);
					item.time = ParseU64(fields[5]);
					item.dirName = fields[6];
					item.displayName = fields[7];
					if (!item.key.empty() && !item.snapshot.empty()) manifest.ppts.push_back(std::move(item));
				}
			}
			return manifest;
		}

		void SaveManifest(const BridgePaths& paths, const Manifest& manifest)
		{
			std::wstring text = L"# PrintSaving snapshots v1\r\n";
			if (manifest.wb.present)
			{
				text += L"wb=1\t" + CleanField(manifest.wb.snapshot) + L"\t" + CleanField(manifest.wb.source) + L"\t" +
					std::to_wstring(manifest.wb.mtime) + L"\t" + std::to_wstring(manifest.wb.size) + L"\t" +
					std::to_wstring(manifest.wb.time) + L"\t" + std::to_wstring(manifest.wb.pageIndex) + L"\t-\r\n";
			}
			for (const auto& item : manifest.ppts)
			{
				text += L"ppt=" + CleanField(item.key) + L"\t" + CleanField(item.snapshot) + L"\t" + CleanField(item.source) +
					L"\t" + std::to_wstring(item.mtime) + L"\t" + std::to_wstring(item.size) + L"\t" +
					std::to_wstring(item.time) + L"\t" + CleanField(item.dirName) + L"\t" + CleanField(item.displayName) + L"\r\n";
			}
			WriteTextFile(paths.snapshotDir + L"snapshots.txt", WideToUtf8(text));
		}

		// ------------------------------------------------------------------
		// 读取 Inkeys 当前进程的实时会话记录
		// ------------------------------------------------------------------
		struct LivePpt
		{
			std::wstring key;
			std::wstring path;
		};

		struct LiveSession
		{
			bool found = false;
			std::wstring whiteboardPath;
			std::int64_t whiteboardPageIndex = -1;
			std::vector<LivePpt> presentations;
		};

		LiveSession ReadLiveSession(const BridgePaths& paths)
		{
			LiveSession session;
			const std::wstring dir = paths.saveRoot + L"session";
			WIN32_FIND_DATAW entry{};
			const HANDLE listing = FindFirstFileW((dir + L"\\*.json").c_str(), &entry);
			if (listing == INVALID_HANDLE_VALUE) return session;
			std::vector<std::wstring> names;
			do
			{
				if (entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
				names.emplace_back(entry.cFileName);
			} while (FindNextFileW(listing, &entry));
			FindClose(listing);
			// 会话名以本地开始时间开头，倒序即从新到旧；Inkeys 自己的会话排在最前。
			std::sort(names.begin(), names.end(), [](const std::wstring& left, const std::wstring& right) { return left > right; });

			for (const auto& name : names)
			{
				std::string raw;
				if (!ReadWholeFile(dir + L"\\" + name, 4u * 1024u * 1024u, raw)) continue;
				json::Value root;
				if (!json::Parse(raw, root) || root.type != json::Value::Type::Object) continue;
				const json::Value* pid = root.Find("pid");
				if (!pid || pid->type != json::Value::Type::Number || !pid->isInteger || pid->integer == 0)
					continue; // 插件注入的待接管记录（pid 0）不是实时会话
				// 取最新的这一份；即使里面还没有任何墨迹文件也算找到。
				session.found = true;
				if (const json::Value* whiteboard = root.Find("whiteboard");
					whiteboard && whiteboard->type == json::Value::Type::Object)
				{
					if (const json::Value* path = whiteboard->Find("path");
						path && path->type == json::Value::Type::String)
						session.whiteboardPath = Utf8ToWide(path->string);
					if (const json::Value* index = whiteboard->Find("currentPageIndex");
						index && index->type == json::Value::Type::Number && index->isInteger && index->integer >= 0)
						session.whiteboardPageIndex = index->integer;
				}
				if (const json::Value* presentations = root.Find("presentations");
					presentations && presentations->type == json::Value::Type::Array)
				{
					for (const auto& value : presentations->array)
					{
						if (value.type != json::Value::Type::Object) continue;
						const json::Value* key = value.Find("key");
						const json::Value* path = value.Find("path");
						if (!key || key->type != json::Value::Type::String || !path || path->type != json::Value::Type::String)
							continue;
						session.presentations.push_back({ Utf8ToWide(key->string), Utf8ToWide(path->string) });
					}
				}
				break;
			}
			return session;
		}

		// ------------------------------------------------------------------
		// 场景识别
		// ------------------------------------------------------------------
		const UInkWorkspace* FindWorkspace(const UInkInfo& info, std::int64_t type)
		{
			for (const auto& workspace : info.workspaces)
				if (workspace.workspaceType == type) return &workspace;
			return nullptr;
		}

		// 识别为白板文件：Header 合法且含 workspaceType = 1。
		bool ProbeWhiteboard(const std::wstring& path, UInkInfo& info)
		{
			info = ProbeUInkFile(path);
			return info.ok && FindWorkspace(info, 1) != nullptr;
		}

		// 识别为 PPT 文件：Header 合法且含 workspaceType = 2 的 Workspace；输出 hostId 作为存储键。
		bool ProbePresentation(const std::wstring& path, UInkInfo& info, std::wstring& hostId, std::wstring& displayName)
		{
			info = ProbeUInkFile(path);
			if (!info.ok) return false;
			const UInkWorkspace* workspace = FindWorkspace(info, 2);
			if (!workspace || !workspace->hasHostId || workspace->hostId.empty()) return false;
			hostId = workspace->hostId;
			displayName = workspace->name;
			return true;
		}

		// ------------------------------------------------------------------
		// 自动保存
		// ------------------------------------------------------------------
		SnapshotSummary RunSnapshotCycleImpl(const BridgePaths& paths, const SnapshotPolicy& policy, const LogFn& log)
		{
			SnapshotSummary summary;
			Manifest manifest = LoadManifest(paths);
			const LiveSession live = ReadLiveSession(paths);
			const std::uint64_t floor = LoadSnapshotFloor(paths);
			bool changed = false;

			if (!policy.whiteboard && !policy.presentation)
			{
				// 未启用自动保存：只统计已有快照。
			}

			// ---- 白板 ----
			if (policy.whiteboard)
			{
				FileStat candidate;
				bool has = false;
				if (live.found && !live.whiteboardPath.empty())
				{
					if (StatFile(live.whiteboardPath, candidate.mtime, candidate.size))
					{
						candidate.path = live.whiteboardPath;
						has = true;
					}
				}
				if (!has) has = FindNewestUInkUnder(paths.saveRoot + L"whiteboard", candidate);
				if (has && floor != 0 && candidate.mtime <= floor) has = false; // 清除快照之前的旧文件不再保存
				if (has)
				{
					const bool same = manifest.wb.present && EqualsNoCase(manifest.wb.source, candidate.path) &&
						manifest.wb.mtime == candidate.mtime && manifest.wb.size == candidate.size &&
						FileExists(paths.snapshotDir + manifest.wb.snapshot);
					if (!same)
					{
						UInkInfo info;
						if (ProbeWhiteboard(candidate.path, info))
						{
							if (!EnsureDirTree(paths.snapshotDir))
							{
								summary.note = L"无法创建快照目录：" + paths.snapshotDir;
								log(3, summary.note);
							}
							else
							{
								const std::wstring destination = paths.snapshotDir + L"whiteboard.uink";
								const DWORD error = CopyFileReadShared(candidate.path, destination);
								if (error == 0)
								{
									manifest.wb.present = true;
									manifest.wb.snapshot = L"whiteboard.uink";
									manifest.wb.source = candidate.path;
									manifest.wb.mtime = candidate.mtime;
									manifest.wb.size = candidate.size;
									manifest.wb.time = static_cast<std::uint64_t>(NowUnix());
									manifest.wb.pageIndex = -1;
									if (live.found && EqualsNoCase(live.whiteboardPath, candidate.path) && live.whiteboardPageIndex >= 0)
										manifest.wb.pageIndex = live.whiteboardPageIndex;
									else if (const UInkWorkspace* workspace = FindWorkspace(info, 1);
										workspace && workspace->hasCurrentPageIndex)
										manifest.wb.pageIndex = static_cast<std::int64_t>(workspace->currentPageIndex);
									changed = true;
									++summary.copied;
								}
								else
								{
									summary.note = L"复制白板墨迹失败：" + LastWin32ErrorText(error);
									log(2, summary.note + L"（" + candidate.path + L"）");
								}
							}
						}
						else if (candidate.size > 0)
						{
							log(2, L"跳过无法识别的白板墨迹文件：" + candidate.path + (info.note.empty() ? L"" : L"（" + info.note + L"）"));
						}
					}
				}
			}

			// ---- PPT ----
			if (policy.presentation)
			{
				struct Candidate
				{
					std::wstring key;       // 会话记录里的键（可能为空，probe 后再定）
					std::wstring path;
					std::wstring dirName;
					std::uint64_t mtime = 0;
					std::uint64_t size = 0;
					bool live = false;
				};
				std::vector<Candidate> candidates;
				std::vector<std::wstring> coveredDirs;

				if (live.found)
				{
					for (const auto& item : live.presentations)
					{
						Candidate candidate;
						candidate.key = item.key;
						candidate.path = item.path;
						candidate.dirName = ParentDirName(item.path);
						candidate.live = true;
						if (!StatFile(candidate.path, candidate.mtime, candidate.size)) continue;
						if (floor != 0 && candidate.mtime <= floor) continue;
						coveredDirs.push_back(candidate.dirName);
						candidates.push_back(std::move(candidate));
					}
				}

				// 实时会话没列出的文稿目录（例如历史残留）：取各目录里最新的文件。
				std::vector<std::wstring> subdirs;
				ListSubDirectories(paths.saveRoot + L"presentation", subdirs);
				for (const auto& sub : subdirs)
				{
					bool covered = false;
					for (const auto& name : coveredDirs) if (EqualsNoCase(name, sub)) { covered = true; break; }
					if (covered) continue;
					FileStat newest;
					if (!FindNewestUInkInDir(paths.saveRoot + L"presentation\\" + sub, newest)) continue;
					if (floor != 0 && newest.mtime <= floor) continue;
					Candidate candidate;
					candidate.path = newest.path;
					candidate.dirName = sub;
					candidate.mtime = newest.mtime;
					candidate.size = newest.size;
					candidates.push_back(std::move(candidate));
				}

				for (const auto& candidate : candidates)
				{
					UInkInfo info;
					std::wstring hostId;
					std::wstring workspaceName;
					if (!ProbePresentation(candidate.path, info, hostId, workspaceName))
					{
						if (candidate.size > 0)
							log(2, L"跳过无法识别的 PPT 墨迹文件：" + candidate.path + (info.note.empty() ? L"" : L"（" + info.note + L"）"));
						continue;
					}
					const std::wstring& key = hostId;
					std::wstring displayName = DisplayNameFromDir(candidate.dirName);
					if (displayName.empty()) displayName = workspaceName.empty() ? key : workspaceName;

					const PptSnapshot* existing = manifest.Find(key);
					if (existing && EqualsNoCase(existing->source, candidate.path) && existing->mtime == candidate.mtime &&
						existing->size == candidate.size && FileExists(paths.snapshotDir + existing->snapshot))
						continue;

					const std::wstring relative = L"ppt\\" + SafeAsciiToken(key, 64) + L"\\ink.uink";
					const std::wstring destination = paths.snapshotDir + relative;
					if (!EnsureDirTree(destination.substr(0, destination.find_last_of(L'\\'))))
					{
						summary.note = L"无法创建快照目录：" + destination;
						log(3, summary.note);
						continue;
					}
					const DWORD error = CopyFileReadShared(candidate.path, destination);
					if (error != 0)
					{
						summary.note = L"复制 PPT 墨迹失败：" + LastWin32ErrorText(error);
						log(2, summary.note + L"（" + candidate.path + L"）");
						continue;
					}
					PptSnapshot* target = manifest.Find(key);
					if (!target)
					{
						manifest.ppts.push_back(PptSnapshot{});
						target = &manifest.ppts.back();
					}
					target->key = key;
					target->snapshot = relative;
					target->source = candidate.path;
					target->mtime = candidate.mtime;
					target->size = candidate.size;
					target->time = static_cast<std::uint64_t>(NowUnix());
					target->dirName = candidate.dirName;
					target->displayName = displayName;
					changed = true;
					++summary.copied;
				}
			}

			if (changed)
			{
				SaveManifest(paths, manifest);
				summary.changed = true;
			}

			if (manifest.wb.present && FileExists(paths.snapshotDir + manifest.wb.snapshot)) summary.whiteboard = 1;
			for (const auto& item : manifest.ppts)
				if (FileExists(paths.snapshotDir + item.snapshot)) ++summary.presentations;
			return summary;
		}

		// ------------------------------------------------------------------
		// 自动恢复
		// ------------------------------------------------------------------
		std::string RandomHex8()
		{
			LARGE_INTEGER counter{};
			QueryPerformanceCounter(&counter);
			const std::uint64_t mixed = static_cast<std::uint64_t>(counter.QuadPart) ^
				(static_cast<std::uint64_t>(GetCurrentProcessId()) * 0x9e3779b97f4a7c15ull) ^
				(static_cast<std::uint64_t>(GetTickCount64()) << 17);
			char buffer[16];
			std::snprintf(buffer, sizeof(buffer), "%08x", static_cast<unsigned>(mixed & 0xffffffffull));
			return buffer;
		}

		std::wstring PendingRestorePath(const BridgePaths& paths)
		{
			return paths.snapshotDir + L"pending-restore.txt";
		}

		RestoreResult SeedRestoreImpl(const BridgePaths& paths, const SnapshotPolicy& policy, const LogFn& log)
		{
			RestoreResult result;
			result.cleanedStale = CleanupPendingRestore(paths, log);
			if (!policy.whiteboard && !policy.presentation) return result;

			const Manifest manifest = LoadManifest(paths);

			bool wantWhiteboard = false;
			std::wstring whiteboardFile;
			std::int64_t whiteboardPageIndex = -1;
			if (policy.whiteboard && manifest.wb.present)
			{
				whiteboardFile = paths.snapshotDir + manifest.wb.snapshot;
				UInkInfo info;
				if (FileExists(whiteboardFile) && ProbeWhiteboard(whiteboardFile, info))
				{
					wantWhiteboard = true;
					whiteboardPageIndex = manifest.wb.pageIndex;
				}
				else
				{
					log(2, L"白板快照不可用，已跳过：" + whiteboardFile);
				}
			}

			std::vector<PptSnapshot> presentations;
			if (policy.presentation)
			{
				for (const auto& item : manifest.ppts)
				{
					const std::wstring file = paths.snapshotDir + item.snapshot;
					UInkInfo info;
					std::wstring hostId;
					std::wstring workspaceName;
					if (FileExists(file) && ProbePresentation(file, info, hostId, workspaceName) && hostId == item.key)
					{
						presentations.push_back(item);
					}
					else
					{
						log(2, L"PPT 快照不可用，已跳过：" + file + L"（期望键 " + item.key + L"）");
					}
				}
			}

			if (!wantWhiteboard && presentations.empty()) return result;

			using json::Value;
			Value root = Value::Obj();
			root.Set("version", Value::Int(1));
			root.Set("pid", Value::Int(0));
			root.Set("startTime", Value::Str(WideToUtf8(NowIsoLocal())));
			root.Set("recoverInk", Value::Bool(true));
			root.Set("clean", Value::Bool(false));
			// "presentation" 不是桌面也不是白板：恢复扫描不会弹窗询问，白板静默装入、PPT 静默等待同一文稿接管。
			root.Set("workspace", Value::Str("presentation"));
			root.Set("desktop", Value::Null());
			if (wantWhiteboard)
			{
				Value whiteboard = Value::Obj();
				whiteboard.Set("path", Value::Str(WideToUtf8(whiteboardFile)));
				whiteboard.Set("fileId", Value::Str(""));
				whiteboard.Set("pending", Value::Null());
				if (whiteboardPageIndex >= 0) whiteboard.Set("currentPageIndex", Value::Int(whiteboardPageIndex));
				root.Set("whiteboard", std::move(whiteboard));
			}
			else
			{
				root.Set("whiteboard", Value::Null());
			}
			Value list = Value::Arr();
			for (const auto& item : presentations)
			{
				Value entry = Value::Obj();
				entry.Set("path", Value::Str(WideToUtf8(paths.snapshotDir + item.snapshot)));
				entry.Set("fileId", Value::Str(""));
				entry.Set("pending", Value::Null());
				entry.Set("key", Value::Str(WideToUtf8(item.key)));
				list.Push(std::move(entry));
			}
			root.Set("presentations", std::move(list));
			Value settled = Value::Obj();
			settled.Set("desktop", Value::Bool(false));
			settled.Set("whiteboard", Value::Bool(false));
			settled.Set("presentations", Value::Arr());
			root.Set("settled", std::move(settled));
			root.Set("failedRecoveryAttempts", Value::Int(0));
			Value desktopClear = Value::Obj();
			desktopClear.Set("generation", Value::Int(0));
			desktopClear.Set("cleared", Value::Bool(false));
			desktopClear.Set("previous", Value::Null());
			desktopClear.Set("previousGeneration", Value::Int(0));
			root.Set("desktopClear", std::move(desktopClear));

			const std::string text = root.Dump(2);
			const std::wstring sessionDir = paths.saveRoot + L"session";
			if (!EnsureDirTree(sessionDir))
			{
				result.note = L"无法创建 Inkeys 会话目录：" + sessionDir;
				log(3, result.note);
				return result;
			}
			const std::wstring base = NowStampMs() + L"_" + std::to_wstring(GetCurrentProcessId()) + L"_" + Utf8ToWide(RandomHex8());
			const std::wstring recordPath = sessionDir + L"\\" + base + L".json";
			if (!WriteTextFile(recordPath, text))
			{
				result.note = L"写入恢复记录失败：" + recordPath;
				log(3, result.note);
				return result;
			}
			if (!EnsureDirTree(paths.snapshotDir))
			{
				result.note = L"无法创建快照目录：" + paths.snapshotDir;
				log(3, result.note);
				return result;
			}
			const std::string pendingText = WideToUtf8(recordPath) + "\n" + text;
			if (!WriteTextFile(PendingRestorePath(paths), pendingText))
				log(2, L"写入待恢复标记失败，下次启动可能无法撤回过期记录");

			result.seeded = true;
			result.whiteboard = wantWhiteboard ? 1 : 0;
			result.presentations = static_cast<int>(presentations.size());
			log(1, L"已登记自动恢复：白板 " + std::to_wstring(result.whiteboard) + L" 份、PPT 批注 " +
				std::to_wstring(result.presentations) + L" 份，等待 Inkeys 恢复扫描接管");
			return result;
		}

		// ------------------------------------------------------------------
		// 手动保存
		// ------------------------------------------------------------------
		ExportResult ExportInkImpl(const BridgePaths& paths, const std::wstring& outputDir, const LogFn& log)
		{
			ExportResult result;
			result.directory = NormalizeDir(outputDir);
			if (result.directory.empty())
			{
				result.error = L"保存目录无效";
				return result;
			}
			if (!EnsureDirTree(result.directory))
			{
				result.error = L"无法创建保存目录：" + result.directory;
				log(3, result.error);
				return result;
			}

			const LiveSession live = ReadLiveSession(paths);
			const std::wstring stamp = NowStamp();

			// ---- 白板 ----
			FileStat whiteboard;
			bool hasWhiteboard = false;
			if (live.found && !live.whiteboardPath.empty() && StatFile(live.whiteboardPath, whiteboard.mtime, whiteboard.size))
			{
				whiteboard.path = live.whiteboardPath;
				hasWhiteboard = true;
			}
			if (!hasWhiteboard) hasWhiteboard = FindNewestUInkUnder(paths.saveRoot + L"whiteboard", whiteboard);
			if (hasWhiteboard)
			{
				UInkInfo info;
				if (ProbeWhiteboard(whiteboard.path, info))
				{
					const std::wstring destination = UniquePath(result.directory, L"whiteboard_" + stamp, L".uink");
					const DWORD error = CopyFileReadShared(whiteboard.path, destination);
					if (error == 0)
					{
						result.files.push_back(destination);
						++result.whiteboard;
					}
					else
					{
						log(2, L"保存白板墨迹失败：" + LastWin32ErrorText(error));
					}
				}
				else
				{
					log(2, L"白板墨迹文件无法识别，未保存：" + whiteboard.path);
				}
			}

			// ---- PPT ----
			struct PptCandidate
			{
				std::wstring path;
				std::wstring dirName;
			};
			std::vector<PptCandidate> candidates;
			std::vector<std::wstring> coveredDirs;
			if (live.found)
			{
				for (const auto& item : live.presentations)
				{
					std::uint64_t mtime = 0, size = 0;
					if (!StatFile(item.path, mtime, size)) continue;
					const std::wstring dirName = ParentDirName(item.path);
					coveredDirs.push_back(dirName);
					candidates.push_back({ item.path, dirName });
				}
			}
			std::vector<std::wstring> subdirs;
			ListSubDirectories(paths.saveRoot + L"presentation", subdirs);
			for (const auto& sub : subdirs)
			{
				bool covered = false;
				for (const auto& name : coveredDirs) if (EqualsNoCase(name, sub)) { covered = true; break; }
				if (covered) continue;
				FileStat newest;
				if (FindNewestUInkInDir(paths.saveRoot + L"presentation\\" + sub, newest))
					candidates.push_back({ newest.path, sub });
			}
			for (const auto& candidate : candidates)
			{
				UInkInfo info;
				std::wstring hostId;
				std::wstring workspaceName;
				if (!ProbePresentation(candidate.path, info, hostId, workspaceName))
				{
					log(2, L"跳过无法识别的 PPT 墨迹文件：" + candidate.path);
					continue;
				}
				std::wstring displayName = DisplayNameFromDir(candidate.dirName);
				if (displayName.empty()) displayName = workspaceName.empty() ? hostId : workspaceName;
				const std::wstring stem = L"presentation_" + SanitizeFileStem(displayName, 40) + L"_" +
					SafeAsciiToken(hostId.substr(0, 8), 8) + L"_" + stamp;
				const std::wstring destination = UniquePath(result.directory, stem, L".uink");
				const DWORD error = CopyFileReadShared(candidate.path, destination);
				if (error == 0)
				{
					result.files.push_back(destination);
					++result.presentations;
				}
				else
				{
					log(2, L"保存 PPT 墨迹失败：" + LastWin32ErrorText(error) + L"（" + candidate.path + L"）");
				}
			}

			result.ok = !result.files.empty();
			if (!result.ok) result.error = L"当前没有可保存的墨迹（白板或 PPT 批注）";
			return result;
		}
	}

	// ----------------------------------------------------------------------
	// 公开接口
	// ----------------------------------------------------------------------
	BridgePaths MakeBridgePaths(const std::wstring& exeDir, const std::wstring& dataDir)
	{
		BridgePaths paths;
		paths.exeDir = NormalizeDir(exeDir);
		paths.saveRoot = paths.exeDir + L"Inkeys\\Save\\Ink\\";
		paths.dataDir = NormalizeDir(dataDir);
		paths.snapshotDir = paths.dataDir + L"AutoSave\\";
		return paths;
	}

	std::wstring JoinPath(const std::wstring& left, const std::wstring& right)
	{
		if (left.empty()) return right;
		if (right.empty()) return left;
		if (right.size() >= 2 && right[1] == L':' &&
			(right[0] >= L'A' && right[0] <= L'Z' || right[0] >= L'a' && right[0] <= L'z'))
			return right;
		if (right.size() >= 2 && right[0] == L'\\' && right[1] == L'\\') return right;
		std::wstring out = left;
		if (out.back() != L'\\' && out.back() != L'/') out.push_back(L'\\');
		out += (right[0] == L'\\') ? right.substr(1) : right;
		return out;
	}

	std::wstring NormalizeDir(const std::wstring& dir)
	{
		if (dir.empty()) return {};
		std::wstring out = dir;
		for (auto& ch : out) if (ch == L'/') ch = L'\\';
		if (out.back() != L'\\') out.push_back(L'\\');
		return out;
	}

	std::wstring TrimText(const std::wstring& text)
	{
		std::size_t begin = 0;
		std::size_t end = text.size();
		while (begin < end && (text[begin] == L' ' || text[begin] == L'\t' || text[begin] == L'\r' || text[begin] == L'\n')) ++begin;
		while (end > begin && (text[end - 1] == L' ' || text[end - 1] == L'\t' || text[end - 1] == L'\r' || text[end - 1] == L'\n')) --end;
		return text.substr(begin, end - begin);
	}

	int CleanupPendingRestore(const BridgePaths& paths, const LogFn& log)
	{
		try
		{
			const std::wstring pendingPath = PendingRestorePath(paths);
			std::string content;
			if (!ReadWholeFile(pendingPath, 256u * 1024u, content)) return 0;
			const std::size_t newline = content.find('\n');
			if (newline == std::string::npos)
			{
				DeleteFileW(pendingPath.c_str());
				return 0;
			}
			std::wstring recordPath = Utf8ToWide(std::string_view(content).substr(0, newline));
			while (!recordPath.empty() && recordPath.back() == L'\r') recordPath.pop_back();
			const std::string expected = content.substr(newline + 1);
			int cleaned = 0;
			std::string actual;
			if (!recordPath.empty() && ReadWholeFile(recordPath, 256u * 1024u, actual) && actual == expected)
			{
				if (DeleteFileW(recordPath.c_str())) cleaned = 1;
			}
			DeleteFileW(pendingPath.c_str());
			if (cleaned && log) log(1, L"已撤回上一次未被 Inkeys 接管的恢复记录");
			return cleaned;
		}
		catch (...)
		{
			return 0;
		}
	}

	SnapshotSummary RunSnapshotCycle(const BridgePaths& paths, const SnapshotPolicy& policy, const LogFn& log)
	{
		try
		{
			return RunSnapshotCycleImpl(paths, policy, log ? log : LogFn([](int, const std::wstring&) {}));
		}
		catch (...)
		{
			SnapshotSummary summary;
			summary.note = L"自动保存快照时发生内部错误";
			if (log) log(3, summary.note);
			return summary;
		}
	}

	RestoreResult SeedRestore(const BridgePaths& paths, const SnapshotPolicy& policy, const LogFn& log)
	{
		try
		{
			return SeedRestoreImpl(paths, policy, log ? log : LogFn([](int, const std::wstring&) {}));
		}
		catch (...)
		{
			RestoreResult result;
			result.note = L"登记自动恢复时发生内部错误";
			if (log) log(3, result.note);
			return result;
		}
	}

	bool ClearSnapshots(const BridgePaths& paths, std::wstring& error)
	{
		try
		{
			bool ok = true;
			const std::wstring files[] = { L"whiteboard.uink", L"snapshots.txt", L"snapshots.txt.tmp" };
			for (const auto& name : files)
			{
				const std::wstring path = paths.snapshotDir + name;
				if (!DeleteFileW(path.c_str()))
				{
					const DWORD code = GetLastError();
					if (code != ERROR_FILE_NOT_FOUND && code != ERROR_PATH_NOT_FOUND)
					{
						ok = false;
						error = L"删除失败：" + path + L"（" + LastWin32ErrorText(code) + L"）";
					}
				}
			}
			if (!DeleteTree(paths.snapshotDir + L"ppt")) { ok = false; if (error.empty()) error = L"删除 PPT 快照目录失败"; }
			return ok;
		}
		catch (...)
		{
			error = L"清除快照时发生内部错误";
			return false;
		}
	}

	void MarkSnapshotFloor(const BridgePaths& paths)
	{
		try
		{
			if (!EnsureDirTree(paths.dataDir)) return;
			const std::uint64_t now = NowFileTime();
			WriteFileAtomic(paths.dataDir + L"autosave-floor.bin", &now, sizeof(now));
		}
		catch (...)
		{
		}
	}

	ExportResult ExportInk(const BridgePaths& paths, const std::wstring& outputDir, const LogFn& log)
	{
		try
		{
			return ExportInkImpl(paths, outputDir, log ? log : LogFn([](int, const std::wstring&) {}));
		}
		catch (...)
		{
			ExportResult result;
			result.error = L"保存墨迹时发生内部错误";
			if (log) log(3, result.error);
			return result;
		}
	}
}
