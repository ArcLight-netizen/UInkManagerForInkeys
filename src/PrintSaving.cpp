// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 ArcLight
//
// PrintSaving：Inkeys 批注保存插件（ABI 0.2.0，原生 C++）。
//
// 功能：
//   * 主栏组件 "save-ink"（保存墨迹）：把当前的白板板书与 PPT 批注保存为 .uink 文件；
//   * 设置项 auto-ppt / auto-whiteboard：自动保存并恢复 PPT 批注与白板批注，
//     下次打开 Inkeys、再次放映同一份 PPT 时自动恢复墨迹。
//
// 插件 ABI 0.2.0 没有直接读写墨迹的服务，墨迹的读写由 InkBridge 通过 Inkeys 3.1 的
// UInk 墨迹存储与会话恢复机制完成，详见 InkBridge.h 与 README.md。

#include "TargetWin7.h" // 最先包含：固定 Windows 7 基线

#include "abi.h"

#include "InkBridge.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <unknwn.h>

#include <atomic>
#include <cstdio>
#include <functional>
#include <new>
#include <string>
#include <utility>

#include <process.h>

namespace
{
	constexpr std::uint32_t kPollIntervalMs = 2000;
	constexpr std::uint32_t kLabelResetMs = 2400;
	constexpr wchar_t kBarLocalId[] = L"save-ink";

	// ------------------------------------------------------------------
	// 小工具
	// ------------------------------------------------------------------
	template <class T>
	class ComPtr
	{
	public:
		ComPtr() = default;
		~ComPtr() { Reset(); }
		ComPtr(const ComPtr&) = delete;
		ComPtr& operator=(const ComPtr&) = delete;

		T* Get() const { return pointer_; }
		explicit operator bool() const { return pointer_ != nullptr; }
		T* operator->() const { return pointer_; }

		// 接管一个已经 AddRef 过的指针。
		void Adopt(T* pointer)
		{
			if (pointer_ == pointer) return;
			Reset();
			pointer_ = pointer;
		}
		void Reset()
		{
			if (pointer_)
			{
				T* pointer = pointer_;
				pointer_ = nullptr;
				pointer->Release();
			}
		}

	private:
		T* pointer_ = nullptr;
	};

	// 用 Win32 原生同步对象，而不是 std::mutex / std::condition_variable：
	// MSVC 14.52 的 STL 在 x86 目标下会把 std::mutex 引入对 GetSystemTimePreciseAsFileTime 的静态导入，
	// 该函数 Windows 8 起才有，DLL 在 Windows 7 上会直接加载失败。SRW 锁与条件变量从 Vista 起就有。
	class Mutex
	{
	public:
		Mutex() noexcept { InitializeSRWLock(&lock_); }
		Mutex(const Mutex&) = delete;
		Mutex& operator=(const Mutex&) = delete;

		void lock() noexcept { AcquireSRWLockExclusive(&lock_); }
		void unlock() noexcept { ReleaseSRWLockExclusive(&lock_); }
		PSRWLOCK native() noexcept { return &lock_; }

	private:
		SRWLOCK lock_;
	};

	class ConditionVariable
	{
	public:
		ConditionVariable() noexcept { InitializeConditionVariable(&cv_); }
		ConditionVariable(const ConditionVariable&) = delete;
		ConditionVariable& operator=(const ConditionVariable&) = delete;

		void notify_all() noexcept { WakeAllConditionVariable(&cv_); }

		// 调用前必须已持有 mutex。谓词成立返回 true（被唤醒），超时返回 false。
		template <class Predicate>
		bool wait_for(Mutex& mutex, std::uint32_t timeoutMs, Predicate predicate) noexcept
		{
			const ULONGLONG deadline = GetTickCount64() + timeoutMs;
			for (;;)
			{
				if (predicate()) return true;
				const ULONGLONG now = GetTickCount64();
				if (now >= deadline) return predicate();
				const ULONGLONG remaining = deadline - now;
				const DWORD slice = remaining > 0x7FFFFFFFull ? 0x7FFFFFFFu : static_cast<DWORD>(remaining);
				if (!SleepConditionVariableSRW(&cv_, mutex.native(), slice, 0))
				{
					// 除超时外的失败极少出现：短暂让出时间片再检查，避免忙等。
					if (GetLastError() != ERROR_TIMEOUT) Sleep(1);
				}
			}
		}

	private:
		CONDITION_VARIABLE cv_;
	};

	class LockGuard
	{
	public:
		explicit LockGuard(Mutex& mutex) noexcept : mutex_(mutex) { mutex_.lock(); }
		~LockGuard() { mutex_.unlock(); }
		LockGuard(const LockGuard&) = delete;
		LockGuard& operator=(const LockGuard&) = delete;

	private:
		Mutex& mutex_;
	};

	std::wstring HexHr(HRESULT hr)
	{
		wchar_t buffer[24]{};
		std::swprintf(buffer, sizeof(buffer) / sizeof(buffer[0]), L"0x%08X", static_cast<unsigned>(hr));
		return buffer;
	}

	std::wstring ExecutableDirectory()
	{
		std::wstring buffer(32768, L'\0');
		const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
		if (length == 0 || length >= buffer.size()) return {};
		buffer.resize(length);
		const std::size_t slash = buffer.find_last_of(L"\\/");
		return slash == std::wstring::npos ? std::wstring() : buffer.substr(0, slash);
	}

	std::wstring LocalDateTimeNow()
	{
		SYSTEMTIME st{};
		GetLocalTime(&st);
		wchar_t buffer[32]{};
		std::swprintf(buffer, sizeof(buffer) / sizeof(buffer[0]), L"%04u-%02u-%02u %02u:%02u:%02u",
			st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
		return buffer;
	}

	template <class T>
	void QueryHostService(IInkeysHost* host, const wchar_t* name, std::uint32_t version, ComPtr<T>& out)
	{
		out.Reset();
		if (!host) return;
		void* raw = nullptr;
		if (SUCCEEDED(host->QueryService(name, version, __uuidof(T), &raw)) && raw)
			out.Adopt(static_cast<T*>(raw));
	}

	// 投递到插件工作线程的一次性任务。
	class TaskCallback final : public IInkeysCallback
	{
	public:
		explicit TaskCallback(std::function<void()> function) : function_(std::move(function)) {}

		HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** object) override
		{
			if (!object) return E_POINTER;
			if (riid == __uuidof(IUnknown) || riid == __uuidof(IInkeysCallback))
			{
				*object = static_cast<IInkeysCallback*>(this);
				AddRef();
				return S_OK;
			}
			*object = nullptr;
			return E_NOINTERFACE;
		}
		ULONG STDMETHODCALLTYPE AddRef() override { return ++references_; }
		ULONG STDMETHODCALLTYPE Release() override
		{
			const ULONG remaining = --references_;
			if (remaining == 0) delete this;
			return remaining;
		}
		HRESULT STDMETHODCALLTYPE Invoke() override
		{
			try
			{
				if (function_) function_();
			}
			catch (...)
			{
				return E_FAIL;
			}
			return S_OK;
		}

	private:
		std::atomic<ULONG> references_{ 1 };
		std::function<void()> function_;
	};

	class PrintSavingPlugin;

	class BarSink final : public IInkeysBarComponentSink
	{
	public:
		explicit BarSink(PrintSavingPlugin* plugin) : plugin_(plugin) {}
		HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** object) override;
		ULONG STDMETHODCALLTYPE AddRef() override { return ++references_; }
		ULONG STDMETHODCALLTYPE Release() override
		{
			const ULONG remaining = --references_;
			if (remaining == 0) delete this;
			return remaining;
		}
		HRESULT STDMETHODCALLTYPE OnClick(const InkeysBarClick* click) override;

	private:
		std::atomic<ULONG> references_{ 1 };
		PrintSavingPlugin* plugin_;
	};

	class SettingsSink final : public IInkeysSettingsSink
	{
	public:
		explicit SettingsSink(PrintSavingPlugin* plugin) : plugin_(plugin) {}
		HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** object) override;
		ULONG STDMETHODCALLTYPE AddRef() override { return ++references_; }
		ULONG STDMETHODCALLTYPE Release() override
		{
			const ULONG remaining = --references_;
			if (remaining == 0) delete this;
			return remaining;
		}
		HRESULT STDMETHODCALLTYPE OnChanged(const wchar_t* itemId) override;
		HRESULT STDMETHODCALLTYPE OnButton(const wchar_t* itemId) override;

	private:
		std::atomic<ULONG> references_{ 1 };
		PrintSavingPlugin* plugin_;
	};

	// ------------------------------------------------------------------
	// 插件对象
	// ------------------------------------------------------------------
	class PrintSavingPlugin final : public IInkeysPlugin
	{
	public:
		explicit PrintSavingPlugin(IInkeysHost* host) : host_(host)
		{
			if (host_) host_->AddRef();
		}
		~PrintSavingPlugin()
		{
			shuttingDown_ = true;
			try { StopBackground(0); } catch (...) {}
			if (host_) host_->Release();
		}

		// IUnknown
		HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** object) override
		{
			if (!object) return E_POINTER;
			if (riid == __uuidof(IUnknown) || riid == __uuidof(IInkeysPlugin))
			{
				*object = static_cast<IInkeysPlugin*>(this);
				AddRef();
				return S_OK;
			}
			*object = nullptr;
			return E_NOINTERFACE;
		}
		ULONG STDMETHODCALLTYPE AddRef() override { return ++references_; }
		ULONG STDMETHODCALLTYPE Release() override
		{
			const ULONG remaining = --references_;
			if (remaining == 0) delete this;
			return remaining;
		}

		// IInkeysPlugin（全部在插件工作线程上执行）
		HRESULT STDMETHODCALLTYPE OnStage(std::uint32_t stage) override
		{
			if (stage == INKEYS_STAGE_STARTUP)
			{
				try { Startup(); }
				catch (...) { try { Log(INKEYS_LOG_ERROR, L"启动回调发生内部错误"); } catch (...) {} }
				return S_OK;
			}
			if (stage == INKEYS_STAGE_READY)
			{
				try { Ready(); }
				catch (...) {}
				return S_OK;
			}
			return S_OK;
		}
		HRESULT STDMETHODCALLTYPE OnShutdown(std::uint32_t deadlineMs) override
		{
			try { Shutdown(deadlineMs); }
			catch (...) {}
			return S_OK;
		}

		// 事件接收对象转发（都在插件工作线程上）
		void HandleBarClick();
		void HandleSettingChanged(const wchar_t* itemId);
		void HandleSettingButton(const wchar_t* itemId);

	private:
		void Startup();
		void Ready();
		void Shutdown(std::uint32_t deadlineMs);

		const wchar_t* Tr(const wchar_t* chinese, const wchar_t* english) const { return chinese_ ? chinese : english; }

		void Log(std::uint32_t level, const std::wstring& message)
		{
			if (logService_) logService_->Write(level, message.c_str());
		}
		printsaving::LogFn LogSink()
		{
			return [this](int level, const std::wstring& message) { Log(static_cast<std::uint32_t>(level), message); };
		}

		bool ReadSettingBool(const wchar_t* id, bool fallback);
		std::wstring ReadSettingString(const wchar_t* id);
		bool WriteSettingString(const wchar_t* id, const std::wstring& value);
		void SetSettingDescription(const wchar_t* id, const wchar_t* text)
		{
			if (settingsService_) settingsService_->SetItemDescription(id, text);
		}

		void RegisterBar();
		void Post(std::function<void()> function);
		bool StartTimer(std::uint32_t intervalMs, bool repeat, std::function<void()> function, std::uint64_t& timerId);
		void CancelLabelTimer();
		void ScheduleLabelReset();

		std::wstring ResolveSaveDir() const;
		std::wstring StatusText() const;
		void RefreshStatusDescription();

		void StartBackground();
		void StopBackground(std::uint32_t waitMs);
		static unsigned __stdcall BackgroundThreadProc(void* parameter);
		void BackgroundLoop();
		void FinishExport(const printsaving::ExportResult& result);
		void ApplySnapshotSummary(const printsaving::SnapshotSummary& summary, std::uint64_t generation);

		// 宿主
		IInkeysHost* host_ = nullptr; // 构造时 AddRef，析构时 Release
		std::atomic<ULONG> references_{ 1 };

		// 宿主服务
		ComPtr<IInkeysLog> logService_;
		ComPtr<IInkeysPaths> pathsService_;
		ComPtr<IInkeysTasks> tasksService_;
		ComPtr<IInkeysBar> barService_;
		ComPtr<IInkeysSettings> settingsService_;
		ComPtr<IInkeysHostInfo> hostInfo_;
		ComPtr<IInkeysBarComponent> bar_;

		std::wstring language_;
		bool chinese_ = false;
		printsaving::BridgePaths paths_;

		// 工作线程状态（只在插件工作线程上读写）
		bool shuttingDown_ = false;
		printsaving::SnapshotPolicy policy_;
		std::wstring saveDirSetting_;
		std::uint64_t labelTimer_ = 0;
		int snapshotWhiteboard_ = 0;
		int snapshotPresentations_ = 0;
		std::wstring snapshotStamp_;
		std::wstring snapshotNote_;
		std::atomic<std::uint64_t> snapshotGeneration_{ 0 }; // 清除快照时递增，用来丢弃清除前算出的旧统计

		// 后台线程共享状态（bgMutex_ 保护）
		Mutex bgMutex_;
		ConditionVariable bgCv_;
		printsaving::SnapshotPolicy bgPolicy_;
		bool bgStop_ = false;
		bool bgRunning_ = false;
		bool pendingExport_ = false;
		std::wstring pendingExportDir_;
		bool snapshotNow_ = false;

		Mutex bridgeMutex_; // 串行化快照、导出与清除
		HANDLE bgThread_ = nullptr; // 用 _beginthreadex 创建的后台线程句柄
		std::atomic<bool> exportBusy_{ false };
	};

	// ------------------------------------------------------------------
	// 事件接收对象
	// ------------------------------------------------------------------
	HRESULT STDMETHODCALLTYPE BarSink::QueryInterface(REFIID riid, void** object)
	{
		if (!object) return E_POINTER;
		if (riid == __uuidof(IUnknown) || riid == __uuidof(IInkeysBarComponentSink))
		{
			*object = static_cast<IInkeysBarComponentSink*>(this);
			AddRef();
			return S_OK;
		}
		*object = nullptr;
		return E_NOINTERFACE;
	}

	HRESULT STDMETHODCALLTYPE BarSink::OnClick(const InkeysBarClick* click)
	{
		try
		{
			if (click && click->size >= sizeof(std::uint32_t) * 2 && plugin_) plugin_->HandleBarClick();
		}
		catch (...)
		{
		}
		return S_OK;
	}

	HRESULT STDMETHODCALLTYPE SettingsSink::QueryInterface(REFIID riid, void** object)
	{
		if (!object) return E_POINTER;
		if (riid == __uuidof(IUnknown) || riid == __uuidof(IInkeysSettingsSink))
		{
			*object = static_cast<IInkeysSettingsSink*>(this);
			AddRef();
			return S_OK;
		}
		*object = nullptr;
		return E_NOINTERFACE;
	}

	HRESULT STDMETHODCALLTYPE SettingsSink::OnChanged(const wchar_t* itemId)
	{
		try
		{
			if (plugin_) plugin_->HandleSettingChanged(itemId);
		}
		catch (...)
		{
		}
		return S_OK;
	}

	HRESULT STDMETHODCALLTYPE SettingsSink::OnButton(const wchar_t* itemId)
	{
		try
		{
			if (plugin_) plugin_->HandleSettingButton(itemId);
		}
		catch (...)
		{
		}
		return S_OK;
	}

	// ------------------------------------------------------------------
	// 设置读写
	// ------------------------------------------------------------------
	bool PrintSavingPlugin::ReadSettingBool(const wchar_t* id, bool fallback)
	{
		if (!settingsService_) return fallback;
		BOOL value = FALSE;
		if (SUCCEEDED(settingsService_->GetBool(id, &value))) return value != FALSE;
		return fallback;
	}

	std::wstring PrintSavingPlugin::ReadSettingString(const wchar_t* id)
	{
		if (!settingsService_) return {};
		IInkeysString* raw = nullptr;
		std::wstring value;
		if (SUCCEEDED(settingsService_->GetString(id, &raw)) && raw)
		{
			value.assign(raw->Data(), raw->Length());
			raw->Release();
		}
		return value;
	}

	bool PrintSavingPlugin::WriteSettingString(const wchar_t* id, const std::wstring& value)
	{
		if (!settingsService_) return false;
		return SUCCEEDED(settingsService_->SetString(id, value.c_str()));
	}

	// ------------------------------------------------------------------
	// 工作线程辅助
	// ------------------------------------------------------------------
	void PrintSavingPlugin::Post(std::function<void()> function)
	{
		if (!tasksService_) return;
		TaskCallback* callback = new (std::nothrow) TaskCallback(std::move(function));
		if (!callback) return;
		// Post 成功时宿主已 AddRef；无论成败都释放我们自己这一份引用。
		tasksService_->Post(callback);
		callback->Release();
	}

	bool PrintSavingPlugin::StartTimer(std::uint32_t intervalMs, bool repeat, std::function<void()> function, std::uint64_t& timerId)
	{
		timerId = 0;
		if (!tasksService_) return false;
		TaskCallback* callback = new (std::nothrow) TaskCallback(std::move(function));
		if (!callback) return false;
		std::uint64_t id = 0;
		const HRESULT hr = tasksService_->SetTimer(intervalMs, repeat ? INKEYS_TIMER_REPEAT : INKEYS_TIMER_ONCE, callback, &id);
		callback->Release();
		if (SUCCEEDED(hr) && id != 0)
		{
			timerId = id;
			return true;
		}
		return false;
	}

	void PrintSavingPlugin::CancelLabelTimer()
	{
		if (labelTimer_ != 0 && tasksService_) tasksService_->CancelTimer(labelTimer_);
		labelTimer_ = 0;
	}

	void PrintSavingPlugin::ScheduleLabelReset()
	{
		CancelLabelTimer();
		std::uint64_t id = 0;
		const bool ok = StartTimer(kLabelResetMs, false, [this]
		{
			labelTimer_ = 0;
			if (bar_) bar_->SetLabel(nullptr); // 传空指针恢复注册时的文字
		}, id);
		if (ok) labelTimer_ = id;
		else if (bar_) bar_->SetLabel(nullptr);
	}

	// ------------------------------------------------------------------
	// 启动 / 就绪 / 退出
	// ------------------------------------------------------------------
	void PrintSavingPlugin::Startup()
	{
		QueryHostService(host_, INKEYS_SERVICE_LOG, INKEYS_SERVICE_LOG_VERSION, logService_);
		QueryHostService(host_, INKEYS_SERVICE_PATHS, INKEYS_SERVICE_PATHS_VERSION, pathsService_);
		QueryHostService(host_, INKEYS_SERVICE_TASKS, INKEYS_SERVICE_TASKS_VERSION, tasksService_);
		QueryHostService(host_, INKEYS_SERVICE_BAR, INKEYS_SERVICE_BAR_VERSION, barService_);
		QueryHostService(host_, INKEYS_SERVICE_SETTINGS, INKEYS_SERVICE_SETTINGS_VERSION, settingsService_);
		QueryHostService(host_, INKEYS_SERVICE_HOST_INFO, INKEYS_SERVICE_HOST_INFO_VERSION, hostInfo_);

		if (hostInfo_)
		{
			IInkeysString* tag = nullptr;
			if (SUCCEEDED(hostInfo_->GetLanguage(&tag)) && tag)
			{
				language_.assign(tag->Data(), tag->Length());
				tag->Release();
			}
		}
		chinese_ = language_.rfind(L"zh", 0) == 0;

		if (!pathsService_ || !tasksService_)
		{
			Log(INKEYS_LOG_ERROR, L"缺少路径或任务服务，插件无法工作");
			return;
		}

		IInkeysString* rawDataDir = nullptr;
		std::wstring dataDir;
		if (SUCCEEDED(pathsService_->GetDataDirectory(&rawDataDir)) && rawDataDir)
		{
			dataDir.assign(rawDataDir->Data(), rawDataDir->Length());
			rawDataDir->Release();
		}
		paths_ = printsaving::MakeBridgePaths(ExecutableDirectory(), dataDir);

		// 订阅设置事件（在读取设置之前，避免漏掉早期改动）。
		if (settingsService_)
		{
			if (auto* sink = new (std::nothrow) SettingsSink(this))
			{
				settingsService_->Subscribe(sink);
				sink->Release();
			}
		}

		// “上次保存位置”只用于展示插件写回的结果，不允许用户编辑。
		if (settingsService_) settingsService_->SetItemEnabled(L"last-save", FALSE);

		policy_.presentation = ReadSettingBool(L"auto-ppt", true);
		policy_.whiteboard = ReadSettingBool(L"auto-whiteboard", true);
		saveDirSetting_ = ReadSettingString(L"save-dir");
		{
			LockGuard lock(bgMutex_);
			bgPolicy_ = policy_;
		}
		RefreshStatusDescription();

		RegisterBar();

		// 自动恢复：在宿主恢复扫描开始之前把快照登记成待接管的会话（只写一份小 JSON）。
		if (policy_.presentation || policy_.whiteboard)
		{
			const printsaving::RestoreResult restored = printsaving::SeedRestore(paths_, policy_, LogSink());
			if (!restored.note.empty()) snapshotNote_ = restored.note;
		}
		else
		{
			printsaving::CleanupPendingRestore(paths_, LogSink());
		}

		StartBackground();
		Log(INKEYS_LOG_INFO, L"PrintSaving 已启动（自动恢复 PPT：" + std::wstring(policy_.presentation ? L"开" : L"关") +
			L"，自动恢复白板：" + (policy_.whiteboard ? L"开" : L"关") + L"）");
	}

	void PrintSavingPlugin::Ready()
	{
		{
			LockGuard lock(bgMutex_);
			snapshotNow_ = true;
		}
		bgCv_.notify_all();
	}

	void PrintSavingPlugin::Shutdown(std::uint32_t deadlineMs)
	{
		shuttingDown_ = true;
		CancelLabelTimer();
		// 宿主目前给 2500 ms：留 500 ms 余量等后台线程做完最后一次快照并退出。
		const std::uint32_t waitMs = deadlineMs > 700 ? deadlineMs - 500 : deadlineMs / 2;
		StopBackground(waitMs);
		bar_.Reset(); // 最后一次 Release 等于注销主栏组件
		Log(INKEYS_LOG_INFO, L"PrintSaving 已停止");
	}

	// ------------------------------------------------------------------
	// 主栏组件
	// ------------------------------------------------------------------
	void PrintSavingPlugin::RegisterBar()
	{
		if (!barService_) return;
		auto* sink = new (std::nothrow) BarSink(this);
		if (!sink) return;
		InkeysBarComponentDesc desc{};
		desc.size = sizeof(desc);
		desc.reserved = 0;
		desc.localId = kBarLocalId;
		desc.title = Tr(L"保存墨迹", L"Save ink");
		desc.label = Tr(L"保存墨迹", L"Save ink");
		desc.description = Tr(L"把当前的白板板书与 PPT 批注保存为 UInk（.uink）文件。",
			L"Save the current whiteboard and PowerPoint annotations as UInk (.uink) files.");
		desc.iconPath = L"icons/save.svg";

		IInkeysBarComponent* component = nullptr;
		const HRESULT hr = barService_->RegisterComponent(&desc, sink, &component);
		sink->Release(); // 宿主受理时已 AddRef
		if (SUCCEEDED(hr) && component)
		{
			bar_.Adopt(component);
		}
		else
		{
			Log(INKEYS_LOG_WARN, L"注册主栏组件 save-ink 失败，HRESULT = " + HexHr(hr));
		}
	}

	std::wstring PrintSavingPlugin::ResolveSaveDir() const
	{
		const std::wstring value = printsaving::TrimText(saveDirSetting_);
		if (value.empty()) return paths_.dataDir + L"Saved\\";
		const bool driveAbsolute = value.size() >= 3 && value[1] == L':' && (value[2] == L'\\' || value[2] == L'/');
		const bool unc = value.size() >= 2 && value[0] == L'\\' && value[1] == L'\\';
		if (driveAbsolute || unc) return value;
		return paths_.dataDir + value; // 相对路径按插件数据目录解析
	}

	std::wstring PrintSavingPlugin::StatusText() const
	{
		if (chinese_)
		{
			std::wstring text = L"当前自动保存快照：白板 " + std::to_wstring(snapshotWhiteboard_) + L" 份、PPT " +
				std::to_wstring(snapshotPresentations_) + L" 份";
			if (!snapshotStamp_.empty()) text += L"（最近更新 " + snapshotStamp_ + L"）";
			text += L"。点击清除后，只有之后新写的墨迹才会再次自动保存。";
			if (!snapshotNote_.empty()) text += L" 最近的问题：" + snapshotNote_;
			return text;
		}
		std::wstring text = L"Auto-saved snapshots: " + std::to_wstring(snapshotWhiteboard_) + L" whiteboard, " +
			std::to_wstring(snapshotPresentations_) + L" presentation(s)";
		if (!snapshotStamp_.empty()) text += L" (updated " + snapshotStamp_ + L")";
		text += L". After clearing, only ink written afterwards is saved again.";
		if (!snapshotNote_.empty()) text += L" Last issue: " + snapshotNote_;
		return text;
	}

	void PrintSavingPlugin::RefreshStatusDescription()
	{
		const std::wstring text = StatusText();
		// 说明文字上限 512 个 UTF-16 码元；超出会被宿主截断，这里先自行截断。
		SetSettingDescription(L"clear-snapshots", text.substr(0, 500).c_str());
	}

	// ------------------------------------------------------------------
	// 点击保存墨迹
	// ------------------------------------------------------------------
	void PrintSavingPlugin::HandleBarClick()
	{
		if (shuttingDown_) return;
		bool expected = false;
		if (!exportBusy_.compare_exchange_strong(expected, true))
		{
			Log(INKEYS_LOG_INFO, L"上一次保存尚未完成，本次点击已忽略");
			return;
		}
		bool running = false;
		{
			LockGuard lock(bgMutex_);
			running = bgRunning_;
			if (running)
			{
				pendingExportDir_ = ResolveSaveDir();
				pendingExport_ = true;
			}
		}
		if (!running)
		{
			exportBusy_.store(false);
			Log(INKEYS_LOG_WARN, L"后台线程未运行，无法保存墨迹");
			return;
		}
		if (bar_) bar_->SetLabel(Tr(L"保存中…", L"Saving..."));
		bgCv_.notify_all();
	}

	void PrintSavingPlugin::FinishExport(const printsaving::ExportResult& result)
	{
		exportBusy_.store(false);
		if (bar_)
		{
			if (result.ok) bar_->SetLabel(Tr(L"已保存", L"Saved"));
			else if (result.error.rfind(L"当前没有", 0) == 0) bar_->SetLabel(Tr(L"无墨迹", L"No ink"));
			else bar_->SetLabel(Tr(L"保存失败", L"Failed"));
		}
		ScheduleLabelReset();

		if (result.ok)
		{
			const std::wstring counts = chinese_
				? L"白板 " + std::to_wstring(result.whiteboard) + L" 份、PPT " + std::to_wstring(result.presentations) + L" 份"
				: std::to_wstring(result.whiteboard) + L" whiteboard, " + std::to_wstring(result.presentations) + L" presentation(s)";
			WriteSettingString(L"last-save", result.directory);
			const std::wstring description = (chinese_ ? L"已保存 " : L"Saved ") + counts +
				(chinese_ ? L" 到 " : L" to ") + result.directory;
			SetSettingDescription(L"last-save", description.substr(0, 500).c_str());
			Log(INKEYS_LOG_INFO, description + (chinese_ ? L"；文件：" : L"; files: ") + [&result]
			{
				std::wstring joined;
				for (const auto& file : result.files)
				{
					if (!joined.empty()) joined += L" | ";
					joined += file;
				}
				return joined;
			}());
		}
		else
		{
			const std::wstring description = (chinese_ ? L"上次保存未完成：" : L"Last save did not complete: ") + result.error;
			SetSettingDescription(L"last-save", description.substr(0, 500).c_str());
			Log(INKEYS_LOG_WARN, description);
		}
	}

	// ------------------------------------------------------------------
	// 设置事件
	// ------------------------------------------------------------------
	void PrintSavingPlugin::HandleSettingChanged(const wchar_t* itemId)
	{
		const std::wstring id = itemId ? itemId : L"";
		if (id == L"auto-ppt" || id == L"auto-whiteboard")
		{
			// 事件只带条目 ID，需要当前值时重新读取。
			policy_.presentation = ReadSettingBool(L"auto-ppt", true);
			policy_.whiteboard = ReadSettingBool(L"auto-whiteboard", true);
			{
				LockGuard lock(bgMutex_);
				bgPolicy_ = policy_;
				if (policy_.presentation || policy_.whiteboard) snapshotNow_ = true;
			}
			bgCv_.notify_all();
			Log(INKEYS_LOG_INFO, L"设置已更新：自动保存并恢复 PPT 批注 = " +
				std::wstring(policy_.presentation ? L"开" : L"关") + L"，白板批注 = " +
				(policy_.whiteboard ? L"开" : L"关"));
		}
		else if (id == L"save-dir")
		{
			saveDirSetting_ = ReadSettingString(L"save-dir");
		}
	}

	void PrintSavingPlugin::HandleSettingButton(const wchar_t* itemId)
	{
		const std::wstring id = itemId ? itemId : L"";
		if (id != L"clear-snapshots") return;
		{
			LockGuard lock(bridgeMutex_);
			printsaving::CleanupPendingRestore(paths_, LogSink());
			std::wstring error;
			if (printsaving::ClearSnapshots(paths_, error))
			{
				printsaving::MarkSnapshotFloor(paths_);
				++snapshotGeneration_; // 让清除前算出的快照统计结果失效
				snapshotWhiteboard_ = 0;
				snapshotPresentations_ = 0;
				snapshotStamp_.clear();
				snapshotNote_.clear();
				Log(INKEYS_LOG_INFO, L"已清除自动保存的墨迹快照");
			}
			else
			{
				Log(INKEYS_LOG_WARN, L"清除自动保存的墨迹快照失败：" + error);
				SetSettingDescription(L"clear-snapshots", (error.empty() ? L"清除失败" : error).substr(0, 500).c_str());
				return;
			}
		}
		RefreshStatusDescription();
	}

	// ------------------------------------------------------------------
	// 后台线程
	// ------------------------------------------------------------------
	unsigned __stdcall PrintSavingPlugin::BackgroundThreadProc(void* parameter)
	{
		auto* self = static_cast<PrintSavingPlugin*>(parameter);
		try
		{
			self->BackgroundLoop();
		}
		catch (...)
		{
		}
		return 0;
	}

	void PrintSavingPlugin::StartBackground()
	{
		try
		{
			{
				LockGuard lock(bgMutex_);
				bgStop_ = false;
				bgPolicy_ = policy_;
				snapshotNow_ = true;
			}
			// 用 _beginthreadex（而非 std::thread）：不引入 STL 线程库对更高版本 Windows 的依赖。
			const std::uintptr_t raw = _beginthreadex(nullptr, 0, &PrintSavingPlugin::BackgroundThreadProc, this, 0, nullptr);
			if (raw == 0)
			{
				LockGuard lock(bgMutex_);
				bgRunning_ = false;
				Log(INKEYS_LOG_ERROR, L"创建后台线程失败，自动保存不可用");
				return;
			}
			LockGuard lock(bgMutex_);
			bgThread_ = reinterpret_cast<HANDLE>(raw);
			bgRunning_ = true;
		}
		catch (...)
		{
			LockGuard lock(bgMutex_);
			bgRunning_ = false;
			Log(INKEYS_LOG_ERROR, L"创建后台线程失败，自动保存不可用");
		}
	}

	void PrintSavingPlugin::StopBackground(std::uint32_t waitMs)
	{
		HANDLE thread = nullptr;
		{
			LockGuard lock(bgMutex_);
			bgStop_ = true;
			thread = bgThread_;
		}
		bgCv_.notify_all();
		if (!thread) return;

		// 退出时限已到时不再等待：关闭句柄，线程自行结束。插件对象因额外持有引用而不会先被析构。
		const DWORD waited = WaitForSingleObject(thread, waitMs);
		CloseHandle(thread);
		{
			LockGuard lock(bgMutex_);
			bgThread_ = nullptr;
		}
		if (waited != WAIT_OBJECT_0 && waitMs > 0)
			Log(INKEYS_LOG_WARN, L"后台线程未在退出时限内结束，已分离");
	}

	void PrintSavingPlugin::BackgroundLoop()
	{
		try
		{
			const printsaving::LogFn sink = LogSink();
			for (;;)
			{
				bool exportNow = false;
				bool snapNow = false;
				bool stopping = false;
				std::wstring exportDir;
				printsaving::SnapshotPolicy policyCopy;
				{
					LockGuard lock(bgMutex_);
					const bool woke = bgCv_.wait_for(bgMutex_, kPollIntervalMs,
						[this] { return bgStop_ || pendingExport_ || snapshotNow_; });
					stopping = bgStop_;
					if (pendingExport_)
					{
						pendingExport_ = false;
						exportNow = true;
						exportDir = pendingExportDir_;
					}
					snapNow = snapshotNow_ || stopping || !woke;
					snapshotNow_ = false;
					policyCopy = bgPolicy_;
				}

				if (snapNow)
				{
					printsaving::SnapshotSummary summary;
					std::uint64_t generation = 0;
					{
						LockGuard lock(bridgeMutex_);
						generation = snapshotGeneration_.load();
						summary = printsaving::RunSnapshotCycle(paths_, policyCopy, sink);
					}
					Post([this, summary, generation] { ApplySnapshotSummary(summary, generation); });
				}
				if (exportNow)
				{
					printsaving::ExportResult result;
					{
						LockGuard lock(bridgeMutex_);
						result = printsaving::ExportInk(paths_, exportDir, sink);
					}
					Post([this, result] { FinishExport(result); });
				}
				if (stopping) break;
			}
		}
		catch (...)
		{
		}
		{
			LockGuard lock(bgMutex_);
			bgRunning_ = false;
		}
	}

	void PrintSavingPlugin::ApplySnapshotSummary(const printsaving::SnapshotSummary& summary, std::uint64_t generation)
	{
		// 快照统计是在后台线程上算的：若期间用户清除了快照，这份结果已经过时，丢弃。
		if (generation != snapshotGeneration_.load()) return;
		snapshotWhiteboard_ = summary.whiteboard;
		snapshotPresentations_ = summary.presentations;
		if (summary.changed) snapshotStamp_ = LocalDateTimeNow();
		if (!summary.note.empty()) snapshotNote_ = summary.note;
		RefreshStatusDescription();
		if (summary.changed)
		{
			Log(INKEYS_LOG_INFO, L"自动保存快照已更新：本次复制 " + std::to_wstring(summary.copied) +
				L" 个文件（白板 " + std::to_wstring(summary.whiteboard) + L" 份、PPT " + std::to_wstring(summary.presentations) + L" 份）");
		}
		else if (!summary.note.empty())
		{
			Log(INKEYS_LOG_WARN, summary.note);
		}
	}
}

// ----------------------------------------------------------------------
// 导出函数（__cdecl，三种架构下名称都不带修饰；x86 由 .def 固定导出名）
// ----------------------------------------------------------------------
extern "C"
{
	__declspec(dllexport) void __cdecl InkeysPluginGetAbiVersion(InkeysPluginAbiVersion* version)
	{
		if (!version || version->size < sizeof(InkeysPluginAbiVersion)) return;
		version->major = INKEYS_PLUGIN_ABI_MAJOR;
		version->minor = INKEYS_PLUGIN_ABI_MINOR;
		version->patch = INKEYS_PLUGIN_ABI_PATCH;
		version->reserved = 0;
	}

	__declspec(dllexport) HRESULT __cdecl InkeysPluginCreate(IInkeysHost* host, IInkeysPlugin** plugin)
	{
		if (!plugin) return E_POINTER;
		*plugin = nullptr;
		if (!host) return E_INVALIDARG;
		try
		{
			auto* instance = new (std::nothrow) PrintSavingPlugin(host);
			if (!instance) return E_OUTOFMEMORY;
			// 故意多持有一份引用：宿主退出时若后台线程未在时限内结束而被分离，线程仍会访问插件对象。
			// 插件 DLL 本身在进程结束前不会卸载，这份引用随进程一起回收，避免对象在线程结束前被析构。
			instance->AddRef();
			*plugin = static_cast<IInkeysPlugin*>(instance);
			return S_OK;
		}
		catch (...)
		{
			return E_FAIL;
		}
	}
}
