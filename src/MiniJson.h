// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 ArcLight
//
// MiniJson：插件内部用的小型 JSON 读写器（UTF-8 文本）。
// 只服务于本插件自己的数据：读取 Inkeys 的实时会话记录、写出恢复用会话记录。
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace printsaving::json
{
	class Value
	{
	public:
		enum class Type { Null, Bool, Number, String, Array, Object };

		Type type = Type::Null;
		bool boolean = false;
		bool isInteger = false;
		std::int64_t integer = 0;
		double number = 0.0;
		std::string string;
		std::vector<Value> array;
		std::vector<std::pair<std::string, Value>> object;

		Value() = default;
		static Value Null() { return Value(); }
		static Value Bool(bool value);
		static Value Int(std::int64_t value);
		static Value Str(std::string value);
		static Value Arr();
		static Value Obj();

		// 对象：查找键（找不到返回 nullptr）。
		const Value* Find(std::string_view key) const;
		// 对象：设置键（已存在则替换，保持原有顺序）。
		Value& Set(std::string key, Value value);
		// 数组：追加。
		Value& Push(Value value);

		// 序列化为 UTF-8 JSON 文本。indent < 0 表示紧凑输出。
		std::string Dump(int indent = 2) const;
	};

	bool Parse(std::string_view text, Value& out, std::string* error = nullptr);
}
