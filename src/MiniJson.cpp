// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 ArcLight
//
#include "MiniJson.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace printsaving::json
{
	Value Value::Bool(bool value)
	{
		Value v;
		v.type = Type::Bool;
		v.boolean = value;
		return v;
	}

	Value Value::Int(std::int64_t value)
	{
		Value v;
		v.type = Type::Number;
		v.isInteger = true;
		v.integer = value;
		v.number = static_cast<double>(value);
		return v;
	}

	Value Value::Str(std::string value)
	{
		Value v;
		v.type = Type::String;
		v.string = std::move(value);
		return v;
	}

	Value Value::Arr()
	{
		Value v;
		v.type = Type::Array;
		return v;
	}

	Value Value::Obj()
	{
		Value v;
		v.type = Type::Object;
		return v;
	}

	const Value* Value::Find(std::string_view key) const
	{
		if (type != Type::Object) return nullptr;
		for (const auto& [name, value] : object)
			if (name == key) return &value;
		return nullptr;
	}

	Value& Value::Set(std::string key, Value value)
	{
		if (type != Type::Object) { type = Type::Object; object.clear(); }
		for (auto& [name, existing] : object)
		{
			if (name == key)
			{
				existing = std::move(value);
				return existing;
			}
		}
		object.emplace_back(std::move(key), std::move(value));
		return object.back().second;
	}

	Value& Value::Push(Value value)
	{
		if (type != Type::Array) { type = Type::Array; array.clear(); }
		array.push_back(std::move(value));
		return array.back();
	}

	namespace
	{
		void AppendEscaped(std::string& out, std::string_view text)
		{
			out.push_back('"');
			for (const unsigned char ch : text)
			{
				switch (ch)
				{
				case '"': out += "\\\""; break;
				case '\\': out += "\\\\"; break;
				case '\b': out += "\\b"; break;
				case '\f': out += "\\f"; break;
				case '\n': out += "\\n"; break;
				case '\r': out += "\\r"; break;
				case '\t': out += "\\t"; break;
				default:
					if (ch < 0x20)
					{
						char buffer[8];
						std::snprintf(buffer, sizeof(buffer), "\\u%04x", static_cast<unsigned>(ch));
						out += buffer;
					}
					else out.push_back(static_cast<char>(ch));
					break;
				}
			}
			out.push_back('"');
		}

		void DumpValue(const Value& value, std::string& out, int indent, int level)
		{
			const bool pretty = indent >= 0;
			const std::string padding = pretty ? std::string(static_cast<std::size_t>(indent * (level + 1)), ' ') : std::string();
			const std::string closing = pretty ? std::string(static_cast<std::size_t>(indent * level), ' ') : std::string();
			const std::string newline = pretty ? "\n" : "";
			switch (value.type)
			{
			case Value::Type::Null: out += "null"; break;
			case Value::Type::Bool: out += value.boolean ? "true" : "false"; break;
			case Value::Type::Number:
				if (value.isInteger)
				{
					out += std::to_string(value.integer);
				}
				else
				{
					char buffer[40];
					std::snprintf(buffer, sizeof(buffer), "%.17g", value.number);
					out += buffer;
				}
				break;
			case Value::Type::String: AppendEscaped(out, value.string); break;
			case Value::Type::Array:
				if (value.array.empty()) { out += "[]"; break; }
				out += "[";
				out += newline;
				for (std::size_t i = 0; i < value.array.size(); ++i)
				{
					out += padding;
					DumpValue(value.array[i], out, indent, level + 1);
					if (i + 1 < value.array.size()) out += ",";
					out += newline;
				}
				out += closing;
				out += "]";
				break;
			case Value::Type::Object:
				if (value.object.empty()) { out += "{}"; break; }
				out += "{";
				out += newline;
				for (std::size_t i = 0; i < value.object.size(); ++i)
				{
					out += padding;
					AppendEscaped(out, value.object[i].first);
					out += pretty ? ": " : ":";
					DumpValue(value.object[i].second, out, indent, level + 1);
					if (i + 1 < value.object.size()) out += ",";
					out += newline;
				}
				out += closing;
				out += "}";
				break;
			}
		}

		struct Parser
		{
			std::string_view text;
			std::size_t pos = 0;
			std::string error;
			int depth = 0;

			bool Fail(const char* message)
			{
				if (error.empty()) error = message;
				return false;
			}

			void SkipWhitespace()
			{
				while (pos < text.size())
				{
					const char ch = text[pos];
					if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') ++pos;
					else break;
				}
			}

			bool ParseValue(Value& out)
			{
				if (++depth > 64) return Fail("嵌套过深");
				SkipWhitespace();
				if (pos >= text.size()) return Fail("意外的结尾");
				bool ok = false;
				const char ch = text[pos];
				if (ch == '{') ok = ParseObject(out);
				else if (ch == '[') ok = ParseArray(out);
				else if (ch == '"') { out = Value(); out.type = Value::Type::String; ok = ParseString(out.string); }
				else if (ch == 't' && text.substr(pos, 4) == "true") { pos += 4; out = Value::Bool(true); ok = true; }
				else if (ch == 'f' && text.substr(pos, 5) == "false") { pos += 5; out = Value::Bool(false); ok = true; }
				else if (ch == 'n' && text.substr(pos, 4) == "null") { pos += 4; out = Value(); ok = true; }
				else if (ch == '-' || (ch >= '0' && ch <= '9')) ok = ParseNumber(out);
				else return Fail("无法识别的值");
				--depth;
				return ok;
			}

			bool ParseObject(Value& out)
			{
				out = Value::Obj();
				++pos; // {
				SkipWhitespace();
				if (pos < text.size() && text[pos] == '}') { ++pos; return true; }
				for (;;)
				{
					SkipWhitespace();
					if (pos >= text.size() || text[pos] != '"') return Fail("对象的键必须是字符串");
					std::string key;
					if (!ParseString(key)) return false;
					SkipWhitespace();
					if (pos >= text.size() || text[pos] != ':') return Fail("缺少冒号");
					++pos;
					Value value;
					if (!ParseValue(value)) return false;
					out.object.emplace_back(std::move(key), std::move(value));
					SkipWhitespace();
					if (pos >= text.size()) return Fail("对象没有结束");
					if (text[pos] == ',') { ++pos; continue; }
					if (text[pos] == '}') { ++pos; return true; }
					return Fail("对象中出现意外字符");
				}
			}

			bool ParseArray(Value& out)
			{
				out = Value::Arr();
				++pos; // [
				SkipWhitespace();
				if (pos < text.size() && text[pos] == ']') { ++pos; return true; }
				for (;;)
				{
					Value value;
					if (!ParseValue(value)) return false;
					out.array.push_back(std::move(value));
					SkipWhitespace();
					if (pos >= text.size()) return Fail("数组没有结束");
					if (text[pos] == ',') { ++pos; continue; }
					if (text[pos] == ']') { ++pos; return true; }
					return Fail("数组中出现意外字符");
				}
			}

			static void AppendUtf8(std::string& out, std::uint32_t cp)
			{
				if (cp <= 0x7f) out.push_back(static_cast<char>(cp));
				else if (cp <= 0x7ff)
				{
					out.push_back(static_cast<char>(0xc0 | (cp >> 6)));
					out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
				}
				else if (cp <= 0xffff)
				{
					out.push_back(static_cast<char>(0xe0 | (cp >> 12)));
					out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
					out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
				}
				else
				{
					out.push_back(static_cast<char>(0xf0 | (cp >> 18)));
					out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3f)));
					out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
					out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
				}
			}

			bool ParseHex4(std::uint32_t& value)
			{
				if (pos + 4 > text.size()) return Fail("\\u 转义不完整");
				value = 0;
				for (int i = 0; i < 4; ++i)
				{
					const char ch = text[pos++];
					value <<= 4;
					if (ch >= '0' && ch <= '9') value |= static_cast<std::uint32_t>(ch - '0');
					else if (ch >= 'a' && ch <= 'f') value |= static_cast<std::uint32_t>(ch - 'a' + 10);
					else if (ch >= 'A' && ch <= 'F') value |= static_cast<std::uint32_t>(ch - 'A' + 10);
					else return Fail("\\u 转义含非法字符");
				}
				return true;
			}

			bool ParseString(std::string& out)
			{
				if (pos >= text.size() || text[pos] != '"') return Fail("缺少引号");
				++pos;
				out.clear();
				while (pos < text.size())
				{
					const unsigned char ch = static_cast<unsigned char>(text[pos++]);
					if (ch == '"') return true;
					if (ch != '\\') { out.push_back(static_cast<char>(ch)); continue; }
					if (pos >= text.size()) return Fail("转义不完整");
					const char esc = text[pos++];
					switch (esc)
					{
					case '"': out.push_back('"'); break;
					case '\\': out.push_back('\\'); break;
					case '/': out.push_back('/'); break;
					case 'b': out.push_back('\b'); break;
					case 'f': out.push_back('\f'); break;
					case 'n': out.push_back('\n'); break;
					case 'r': out.push_back('\r'); break;
					case 't': out.push_back('\t'); break;
					case 'u':
					{
						std::uint32_t cp = 0;
						if (!ParseHex4(cp)) return false;
						if (cp >= 0xd800 && cp <= 0xdbff)
						{
							if (pos + 2 <= text.size() && text[pos] == '\\' && text[pos + 1] == 'u')
							{
								pos += 2;
								std::uint32_t low = 0;
								if (!ParseHex4(low)) return false;
								if (low >= 0xdc00 && low <= 0xdfff)
									cp = 0x10000 + ((cp - 0xd800) << 10) + (low - 0xdc00);
								else return Fail("代理对不合法");
							}
							else return Fail("代理对不完整");
						}
						AppendUtf8(out, cp);
						break;
					}
					default: return Fail("不支持的转义");
					}
				}
				return Fail("字符串没有结束");
			}

			bool ParseNumber(Value& out)
			{
				const std::size_t start = pos;
				if (text[pos] == '-') ++pos;
				while (pos < text.size() && text[pos] >= '0' && text[pos] <= '9') ++pos;
				bool isFloat = false;
				if (pos < text.size() && text[pos] == '.')
				{
					isFloat = true;
					++pos;
					while (pos < text.size() && text[pos] >= '0' && text[pos] <= '9') ++pos;
				}
				if (pos < text.size() && (text[pos] == 'e' || text[pos] == 'E'))
				{
					isFloat = true;
					++pos;
					if (pos < text.size() && (text[pos] == '+' || text[pos] == '-')) ++pos;
					while (pos < text.size() && text[pos] >= '0' && text[pos] <= '9') ++pos;
				}
				const std::string token(text.substr(start, pos - start));
				if (token.empty() || token == "-") return Fail("数字不合法");
				out = Value();
				out.type = Value::Type::Number;
				if (!isFloat)
				{
					char* end = nullptr;
					errno = 0;
					const long long parsed = std::strtoll(token.c_str(), &end, 10);
					if (errno == 0 && end && *end == '\0')
					{
						out.isInteger = true;
						out.integer = static_cast<std::int64_t>(parsed);
						out.number = static_cast<double>(parsed);
						return true;
					}
				}
				char* end = nullptr;
				const double parsed = std::strtod(token.c_str(), &end);
				if (!end || *end != '\0' || !std::isfinite(parsed)) return Fail("数字不合法");
				out.isInteger = false;
				out.number = parsed;
				return true;
			}
		};
	}

	bool Parse(std::string_view text, Value& out, std::string* error)
	{
		Parser parser;
		parser.text = text;
		// 跳过 UTF-8 BOM
		if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xef &&
			static_cast<unsigned char>(text[1]) == 0xbb && static_cast<unsigned char>(text[2]) == 0xbf)
			parser.pos = 3;
		Value value;
		const bool ok = parser.ParseValue(value);
		if (ok)
		{
			parser.SkipWhitespace();
			if (parser.pos != parser.text.size())
			{
				if (error) *error = "结尾有多余内容";
				return false;
			}
			out = std::move(value);
			return true;
		}
		if (error) *error = parser.error.empty() ? "JSON 解析失败" : parser.error;
		return false;
	}

	std::string Value::Dump(int indent) const
	{
		std::string out;
		DumpValue(*this, out, indent, 0);
		return out;
	}
}
