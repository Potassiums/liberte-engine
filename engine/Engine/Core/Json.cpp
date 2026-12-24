#include "Engine/Core/Json.h"

#include "Engine/Core/File.h"
#include "Engine/Core/Text.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <format>
#include <unordered_set>

namespace Engine
{

namespace
{

// Deeper nesting is an error, not a stack overflow. Our own files use about ten levels.
constexpr int s_DeepestNesting = 200;
constexpr size_t s_LineWidth = 120;

std::string WriteReal(double value)
{
	std::array<char, 32> text;
	const auto end = std::to_chars(text.data(), text.data() + text.size(), value).ptr;
	return std::string(text.data(), end);
}

void WriteString(std::string& out, std::string_view text)
{
	out += '"';
	for (const char c : text)
	{
		switch (c)
		{
		case '"':
			out += "\\\"";
			break;
		case '\\':
			out += "\\\\";
			break;
		case '\n':
			out += "\\n";
			break;
		case '\r':
			out += "\\r";
			break;
		case '\t':
			out += "\\t";
			break;
		default:
			if (static_cast<unsigned char>(c) < 0x20)
				out += std::format("\\u{:04x}", static_cast<unsigned>(c));
			else
				out += c;
		}
	}
	out += '"';
}

class Writer
{
public:
	Writer(std::string& out, JsonStyle style)
		: m_Out(out),
		  m_Pretty(style == JsonStyle::Pretty)
	{
	}

	void Write(const Json& value)
	{
		switch (value.GetKind())
		{
		case Json::Kind::Null:
			m_Out += "null";
			break;
		case Json::Kind::Bool:
			m_Out += value.AsBool() ? "true" : "false";
			break;
		case Json::Kind::Integer:
			m_Out += std::to_string(value.AsInteger());
			break;
		case Json::Kind::Real:
			m_Out += WriteReal(value.AsReal());
			break;
		case Json::Kind::String:
			WriteString(m_Out, value.AsString());
			break;
		case Json::Kind::Array:
			WriteArray(value.AsArray());
			break;
		case Json::Kind::Object:
			WriteObject(value.AsObject());
			break;
		}
	}

private:
	void WriteArray(const Json::Array& array)
	{
		m_Out += '[';
		if (!m_Pretty)
		{
			for (size_t i = 0; i < array.size(); i++)
			{
				if (i > 0)
					m_Out += ',';
				Write(array[i]);
			}
		}
		else if (IsPlain(array) || IsRow(array))
			WriteInLines(array);
		else
		{
			m_Depth++;
			for (size_t i = 0; i < array.size(); i++)
			{
				if (i > 0)
					m_Out += ',';
				BreakLine();
				Write(array[i]);
			}
			m_Depth--;
			BreakLine();
		}
		m_Out += ']';
	}

	static bool IsPlain(const Json::Array& array)
	{
		return std::ranges::none_of(array, [](const Json& element) { return element.IsArray() || element.IsObject(); });
	}
	// Of several values that belong together, some of which are small lists: a corner of a mesh, say.
	static bool IsRow(const Json::Array& array)
	{
		return !array[0].IsArray() &&
			   std::ranges::all_of(array, [](const Json& element)
				   { return element.IsArray() ? IsPlain(element.AsArray()) : !element.IsObject(); });
	}

	static std::string InLine(const Json& value)
	{
		std::string text;
		if (!value.IsArray())
			Writer(text, JsonStyle::Compact).Write(value);
		else
		{
			for (const Json& element : value.AsArray())
				text += (text.empty() ? "[" : ", ") + InLine(element);
			text += text.empty() ? "[]" : "]";
		}
		return text;
	}

	// On the line it is on if it fits, else on lines of its own, each filled.
	void WriteInLines(const Json::Array& array)
	{
		std::vector<std::string> texts;
		texts.reserve(array.size());
		size_t length = LineLength() + 2;
		for (const Json& element : array)
		{
			texts.push_back(InLine(element));
			length += texts.back().size() + 2;
		}
		const bool wrap = length > s_LineWidth && array.size() > 1;
		if (wrap)
		{
			m_Depth++;
			BreakLine();
		}
		for (size_t i = 0; i < texts.size(); i++)
		{
			if (i > 0)
			{
				m_Out += ',';
				if (wrap && LineLength() + texts[i].size() + 2 > s_LineWidth)
					BreakLine();
				else
					m_Out += ' ';
			}
			m_Out += texts[i];
		}
		if (wrap)
		{
			m_Depth--;
			BreakLine();
		}
	}

	void WriteObject(const Json::Object& object)
	{
		m_Out += '{';
		m_Depth++;
		for (size_t i = 0; i < object.size(); i++)
		{
			if (i > 0)
				m_Out += ',';
			if (m_Pretty)
				BreakLine();
			WriteString(m_Out, object[i].Name);
			m_Out += m_Pretty ? ": " : ":";
			Write(object[i].Value);
		}
		m_Depth--;
		if (m_Pretty && !object.empty())
			BreakLine();
		m_Out += '}';
	}

	void BreakLine()
	{
		m_Out += '\n';
		m_LineStart = m_Out.size();
		m_Out.append(m_Depth, '\t');
	}

	// As it looks with tabs of four.
	size_t LineLength() const { return m_Out.size() - m_LineStart + 3 * m_Depth; }

	std::string& m_Out;
	bool m_Pretty;
	size_t m_Depth = 0;
	size_t m_LineStart = 0;
};

class Reader
{
public:
	Reader(std::string_view text, std::string_view file)
		: m_Text(text),
		  m_File(file)
	{
	}

	Result<Json> ReadAll()
	{
		if (m_Text.starts_with("\xEF\xBB\xBF")) // Some Windows editors begin a file with this mark.
			Skip(3);
		if (const std::optional<size_t> bad = FindInvalidUtf8(m_Text))
		{
			while (m_At < *bad)
				Advance();
			return Fail("this is not UTF-8 text");
		}
		Json value;
		if (!ReadValue(value))
			return *m_Error;
		SkipSpace();
		if (m_At < m_Text.size())
			return Fail("more text after the end of the value");
		return value;
	}

private:
	bool AtEnd() const { return m_At >= m_Text.size(); }
	char Peek() const { return AtEnd() ? '\0' : m_Text[m_At]; }

	void Advance()
	{
		const char c = m_Text[m_At++];
		if (c == '\n')
		{
			m_Line++;
			m_Column = 1;
		}
		else if ((c & 0xC0) != 0x80) // The later bytes of a character don't count.
			m_Column++;
	}
	void Skip(size_t bytes) { m_At += bytes; }

	void SkipSpace()
	{
		while (!AtEnd() && (Peek() == ' ' || Peek() == '\t' || Peek() == '\n' || Peek() == '\r'))
			Advance();
	}

	Error Fail(std::string message)
	{
		m_Error = Error{std::move(message), std::string(m_File), m_Line, m_Column};
		return *m_Error;
	}
	bool Failed(std::string message)
	{
		Fail(std::move(message));
		return false;
	}

	std::string DescribeNext() const
	{
		if (AtEnd())
			return "the end of the text";
		if (static_cast<unsigned char>(Peek()) < 0x20)
			return "a line break or control character";
		size_t end = m_At + 1;
		while (end < m_Text.size() && (m_Text[end] & 0xC0) == 0x80)
			end++;
		return std::format("'{}'", m_Text.substr(m_At, end - m_At));
	}

	bool ReadValue(Json& out)
	{
		SkipSpace();
		const int line = m_Line, column = m_Column;
		const char c = Peek();
		bool good = false;
		if (c == '{')
			good = ReadObject(out);
		else if (c == '[')
			good = ReadArray(out);
		else if (c == '"')
		{
			std::string text;
			good = ReadString(text);
			out = Json(std::move(text));
		}
		else if (c == '-' || (c >= '0' && c <= '9'))
			good = ReadNumber(out);
		else
			good = ReadWord(out);
		out.SetPlace(line, column);
		return good;
	}

	bool ReadWord(Json& out)
	{
		size_t end = m_At;
		while (end < m_Text.size() &&
			   ((m_Text[end] >= 'a' && m_Text[end] <= 'z') || (m_Text[end] >= 'A' && m_Text[end] <= 'Z')))
			end++;
		const std::string_view word = m_Text.substr(m_At, end - m_At);
		if (word == "true")
			out = true;
		else if (word == "false")
			out = false;
		else if (word == "null")
			out = nullptr;
		else if (word.empty())
			return Failed(std::format("expected a value, found {}", DescribeNext()));
		else
			return Failed(std::format(
				"'{}' is not a value. Text needs quotation marks; the words are true, false and null", word));
		m_Column += static_cast<int>(word.size());
		Skip(word.size());
		return true;
	}

	bool ReadNumber(Json& out)
	{
		const size_t start = m_At;
		size_t end = m_At;
		const auto digits = [&]
		{
			const size_t first = end;
			while (end < m_Text.size() && m_Text[end] >= '0' && m_Text[end] <= '9')
				end++;
			return end - first;
		};
		const auto next = [&] { return end < m_Text.size() ? m_Text[end] : '\0'; };
		if (next() == '-')
			end++;
		const size_t firstDigit = end;
		const size_t whole = digits();
		bool good = whole > 0 && !(whole > 1 && m_Text[firstDigit] == '0');
		bool isReal = false;
		if (next() == '.')
		{
			isReal = true;
			end++;
			good = digits() > 0 && good;
		}
		if (next() == 'e' || next() == 'E')
		{
			isReal = true;
			end++;
			if (next() == '+' || next() == '-')
				end++;
			good = digits() > 0 && good;
		}
		const std::string_view text = m_Text.substr(start, end - start);
		if (!good)
			return Failed(std::format("'{}' is not a number as JSON writes them, such as 12, -0.5 or 1e3", text));
		if (text == "-0") // As a whole number it would lose its sign.
			out = -0.0;
		else if (!isReal)
		{
			int64_t value = 0;
			if (std::from_chars(text.data(), text.data() + text.size(), value).ec != std::errc())
				return Failed(std::format("{} is too large for a whole number", text));
			out = value;
		}
		else
		{
			const std::optional<double> value = ParseReal(text);
			if (!value)
				return Failed(std::format("{} is too large or too small", text));
			out = *value;
		}
		m_Column += static_cast<int>(text.size());
		Skip(text.size());
		return true;
	}

	bool ReadHexDigits(uint32_t& out)
	{
		out = 0;
		for (int i = 0; i < 4; i++)
		{
			const char c = Peek();
			uint32_t digit = 0;
			if (c >= '0' && c <= '9')
				digit = c - '0';
			else if (c >= 'a' && c <= 'f')
				digit = c - 'a' + 10;
			else if (c >= 'A' && c <= 'F')
				digit = c - 'A' + 10;
			else
				return Failed("\\u needs four hexadecimal digits");
			out = out * 16 + digit;
			Advance();
		}
		return true;
	}

	bool ReadEscape(std::string& out)
	{
		const char c = Peek();
		constexpr std::string_view codes = "\"\\/bfnrt";
		constexpr std::string_view meanings = "\"\\/\b\f\n\r\t";
		if (const size_t code = codes.find(c); c != '\0' && code != std::string_view::npos)
		{
			out += meanings[code];
			Advance();
			return true;
		}
		if (c != 'u')
			return Failed(
				std::format("\\ before {} means nothing. A backslash itself is written \\\\", DescribeNext()));
		Advance();
		uint32_t point = 0;
		if (!ReadHexDigits(point))
			return false;
		if (point >= 0xD800 && point < 0xDC00)
		{
			uint32_t second = 0;
			if (Peek() == '\\')
			{
				Advance();
				if (Peek() == 'u')
				{
					Advance();
					if (!ReadHexDigits(second))
						return false;
				}
			}
			if (second < 0xDC00 || second > 0xDFFF)
				return Failed("the second half of a \\u pair is missing");
			point = 0x10000 + ((point - 0xD800) << 10) + (second - 0xDC00);
		}
		else if (point >= 0xDC00 && point <= 0xDFFF)
			return Failed("the first half of a \\u pair is missing");
		AppendUtf8(out, point);
		return true;
	}

	bool ReadString(std::string& out)
	{
		Advance();
		while (true)
		{
			// Most text has nothing special in it, so whole stretches are taken at once.
			const size_t start = m_At;
			while (!AtEnd() && Peek() != '"' && Peek() != '\\' && static_cast<unsigned char>(Peek()) >= 0x20)
				Advance();
			out.append(m_Text, start, m_At - start);
			if (AtEnd())
				return Failed("the text ends without its closing quotation mark");
			if (Peek() == '"')
			{
				Advance();
				return true;
			}
			if (Peek() != '\\')
				return Failed("a line break or control character inside a text. It is written \\n, \\t or \\u00..");
			Advance();
			if (!ReadEscape(out))
				return false;
		}
	}

	bool Enter()
	{
		if (++m_Depth > s_DeepestNesting)
			return Failed(std::format("nested deeper than {} levels", s_DeepestNesting));
		Advance();
		SkipSpace();
		return true;
	}

	bool ReadArray(Json& out)
	{
		if (!Enter())
			return false;
		Json::Array array;
		if (Peek() != ']')
		{
			while (true)
			{
				if (!ReadValue(array.emplace_back()))
					return false;
				SkipSpace();
				if (Peek() == ']')
					break;
				if (Peek() != ',')
					return Failed(std::format("expected ',' or ']', found {}", DescribeNext()));
				Advance();
				SkipSpace();
				if (Peek() == ']')
					return Failed("a ',' before the closing ']'");
			}
		}
		Advance();
		m_Depth--;
		out = Json(std::move(array));
		return true;
	}

	bool ReadObject(Json& out)
	{
		if (!Enter())
			return false;
		Json::Object object;
		std::unordered_set<std::string> names;
		if (Peek() != '}')
		{
			while (true)
			{
				if (Peek() != '"')
					return Failed(std::format("expected a name in quotation marks, found {}", DescribeNext()));
				const int line = m_Line, column = m_Column;
				Json::Member& member = object.emplace_back();
				if (!ReadString(member.Name))
					return false;
				if (!names.insert(member.Name).second)
				{
					m_Line = line;
					m_Column = column;
					return Failed(std::format("\"{}\" is in here twice", member.Name));
				}
				SkipSpace();
				if (Peek() != ':')
					return Failed(std::format("expected ':' after \"{}\", found {}", member.Name, DescribeNext()));
				Advance();
				if (!ReadValue(member.Value))
					return false;
				SkipSpace();
				if (Peek() == '}')
					break;
				if (Peek() != ',')
					return Failed(std::format("expected ',' or '}}', found {}", DescribeNext()));
				Advance();
				SkipSpace();
				if (Peek() == '}')
					return Failed("a ',' before the closing '}'");
			}
		}
		Advance();
		m_Depth--;
		out = Json(std::move(object));
		return true;
	}

	std::string_view m_Text;
	std::string_view m_File;
	size_t m_At = 0;
	int m_Line = 1;
	int m_Column = 1;
	int m_Depth = 0;
	std::optional<Error> m_Error;
};

} // namespace

Json::Json(double value)
{
	if (std::isfinite(value))
		m_Value = value;
}

Json::Json(float value)
{
	if (!std::isfinite(value))
		return;
	std::array<char, 32> text;
	const auto end = std::to_chars(text.data(), text.data() + text.size(), value).ptr;
	const double shortest = *ParseReal(std::string_view(text.data(), end));
	// For one number (7.038531e-26, and its negative) the detour over a double rounds the wrong way: it is written
	// long.
	m_Value = static_cast<float>(shortest) == value ? shortest : static_cast<double>(value);
}

Json Json::MakeArray(std::initializer_list<Json> elements)
{
	return Json(Array(elements));
}

Json Json::MakeObject(std::initializer_list<Member> members)
{
	return Json(Object(members));
}

double Json::AsReal() const
{
	return IsInteger() ? static_cast<double>(AsInteger()) : std::get<double>(m_Value);
}

const Json* Json::Find(std::string_view name) const
{
	if (!IsObject())
		return nullptr;
	const auto found = std::ranges::find(AsObject(), name, &Member::Name);
	return found == AsObject().end() ? nullptr : &found->Value;
}

Json* Json::Find(std::string_view name)
{
	return const_cast<Json*>(std::as_const(*this).Find(name));
}

void Json::Set(std::string_view name, Json value)
{
	if (Json* existing = Find(name))
		*existing = std::move(value);
	else
		AsObject().push_back({std::string(name), std::move(value)});
}

bool Json::Remove(std::string_view name)
{
	return std::erase_if(AsObject(), [&](const Member& member) { return member.Name == name; }) > 0;
}

std::string Json::DescribeValue() const
{
	switch (GetKind())
	{
	case Kind::Null:
		return "null";
	case Kind::Bool:
		return AsBool() ? "true" : "false";
	case Kind::Integer:
	case Kind::Real:
		return "the number " + WriteJson(*this, JsonStyle::Compact);
	case Kind::String:
		return AsString().size() <= 60 ? "the text " + WriteJson(*this, JsonStyle::Compact) : "a long text";
	case Kind::Array:
		return std::format("a list of {}", AsArray().size());
	case Kind::Object:
		return "an object";
	}
	return {};
}

// The variant's own comparison asks for it, although objects are compared above.
static bool operator==(const Json::Member& a, const Json::Member& b)
{
	return a.Name == b.Name && a.Value == b.Value;
}

bool operator==(const Json& a, const Json& b)
{
	if (a.IsNumber() && b.IsNumber())
		return a.IsInteger() && b.IsInteger() ? a.AsInteger() == b.AsInteger() : a.AsReal() == b.AsReal();
	if (a.GetKind() != b.GetKind())
		return false;
	if (!a.IsObject())
		return a.m_Value == b.m_Value;
	return a.AsObject().size() == b.AsObject().size() && std::ranges::all_of(a.AsObject(),
															 [&](const Json::Member& member)
															 {
																 const Json* other = b.Find(member.Name);
																 return other && *other == member.Value;
															 });
}

std::string WriteJson(const Json& value, JsonStyle style)
{
	std::string out;
	Writer(out, style).Write(value);
	if (style == JsonStyle::Pretty)
		out += '\n';
	return out;
}

Result<Json> ReadJson(std::string_view text, std::string_view file)
{
	return Reader(text, file).ReadAll();
}

Result<Json> ReadJsonFile(const std::filesystem::path& path)
{
	const Result<std::string> text = ReadTextFile(path);
	if (!text)
		return text.GetError();
	return ReadJson(*text, PathToUtf8(path));
}

Result<void> WriteJsonFile(const std::filesystem::path& path, const Json& value)
{
	return WriteTextFile(path, WriteJson(value));
}

} // namespace Engine
