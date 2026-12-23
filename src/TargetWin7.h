// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 ArcLight
//
// TargetWin7.h：把本插件固定为 Windows 7 基线，兼容 Inkeys 支持的 Windows 7 SP1 环境。
//
// 必须在包含任何 Windows SDK 头文件（包括 abi.h 间接包含的 unknwn.h）之前包含。
// 定义这些宏后，MSVC STL 与 Windows 头文件只会引用 Windows 7 已有的 API，
// 不会按 Windows 8 / 10 的基线生成 WaitOnAddress、GetSystemTimePreciseAsFileTime 等导入。
#pragma once

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601 // Windows 7
#endif
#ifndef WINVER
#define WINVER 0x0601
#endif
#ifndef _WIN32_IE
#define _WIN32_IE 0x0700
#endif
#ifndef NTDDI_VERSION
#define NTDDI_VERSION 0x06010000 // NTDDI_WIN7
#endif
