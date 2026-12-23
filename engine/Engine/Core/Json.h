#pragma once
// JSON values, with a reader that says where a mistake is and a writer that always writes the same value the same way.
//
// Every value remembers the line and column it was read from, so that whoever finds later that it makes no sense (an
// unknown component, a range that is negative) can still point at the place in the file.
#include "Engine/Core/Result.h"

#include <concepts>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace Engine
{

class Json
{
public:
	enum class Kind : uint8_t
	{
		Null,
		Bool,
		Integer, // Written without a fraction or exponent.
		Real,
		String,
		Array,
		Object,
	};
	struct Member;
	using Array = std::vector<Json>;
	using Object = std::vector<Member>; // In the order they were added or read.

	Json() = default;
	Json(std::nullptr_t) {}
	template <std::same_as<bool> T>
	Json(T value)
		: m_Value(value)
	{
	}
	template <std::integral T>
		requires(!std::same_as<T, bool>)
	Json(T value)
		: m_Value(static_cast<int64_t>(value))
	{
		assert(std::in_range<int64_t>(value));
	}
	// Infinity and "not a number" cannot be written in JSON: they become null.
	Json(double value);
	// The shortest decimal number that gives the same float again: 0.1f is 0.1, not 0.10000000149011612.
	Json(float value);
	Json(std::string value)
		: m_Value(std::move(value))
	{
	}
	Json(std::string_view value)
		: m_Value(std::string(value))
	{
	}
	Json(const char* value)
		: m_Value(std::string(value))
	{
	}
	Json(Array value)
		: m_Value(std::move(value))
	{
	}
	Json(Object value)
		: m_Value(std::move(value))
	{
	}
	static Json MakeArray(std::initializer_list<Json> elements = {});
	static Json MakeObject(std::initializer_list<Member> members = {});

	Kind GetKind() const { return static_cast<Kind>(m_Value.index()); }
	bool IsNull() const { return GetKind() == Kind::Null; }
	bool IsBool() const { return GetKind() == Kind::Bool; }
	bool IsInteger() const { return GetKind() == Kind::Integer; }
	bool IsNumber() const { return GetKind() == Kind::Integer || GetKind() == Kind::Real; }
	bool IsString() const { return GetKind() == Kind::String; }
	bool IsArray() const { return GetKind() == Kind::Array; }
	bool IsObject() const { return GetKind() == Kind::Object; }

	// Each may only be asked of its own kind (AsReal: of any number).
	bool AsBool() const { return std::get<bool>(m_Value); }
	int64_t AsInteger() const { return std::get<int64_t>(m_Value); }
	double AsReal() const;
	const std::string& AsString() const { return std::get<std::string>(m_Value); }
	const Array& AsArray() const { return std::get<Array>(m_Value); }
	Array& AsArray() { return std::get<Array>(m_Value); }
	const Object& AsObject() const { return std::get<Object>(m_Value); }
	Object& AsObject() { return std::get<Object>(m_Value); }

	// Of an object. Null when it has no such member, or is no object.
	const Json* Find(std::string_view name) const;
	Json* Find(std::string_view name);
	// Of an object: replaces the member in its place, or adds it at the end.
	void Set(std::string_view name, Json value);
	bool Remove(std::string_view name);
	// Of an array.
	void Append(Json value) { AsArray().push_back(std::move(value)); }

	// "the text \"bright\"", "the number 3", "a list": for messages.
	std::string DescribeValue() const;

	// 0 when the value was not read from text.
	int Line() const { return m_Line; }
	int Column() const { return m_Column; }
	void SetPlace(int line, int column)
	{
		m_Line = line;
		m_Column = column;
	}
	Error ErrorHere(std::string message, std::string file = {}) const
	{
		return {std::move(message), std::move(file), m_Line, m_Column};
	}

	// The same content: neither the order of members nor the place counts, and 1 equals 1.0.
	friend bool operator==(const Json& a, const Json& b);

private:
	// In the order of Kind.
	std::variant<std::nullptr_t, bool, int64_t, double, std::string, Array, Object> m_Value;
	int m_Line = 0;
	int m_Column = 0;
};

struct Json::Member
{
	std::string Name;
	Json Value;
};

enum class JsonStyle : uint8_t
{
	Pretty,  // For files: indented by tabs, a list of plain values on one line as far as it fits.
	Compact, // For messages: no line breaks.
};

std::string WriteJson(const Json& value, JsonStyle style = JsonStyle::Pretty);
// Strict JSON; names may not repeat within an object. `file` is only for messages.
Result<Json> ReadJson(std::string_view text, std::string_view file = {});

Result<Json> ReadJsonFile(const std::filesystem::path& path);
Result<void> WriteJsonFile(const std::filesystem::path& path, const Json& value);

} // namespace Engine
