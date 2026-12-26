#include "Engine/Animation/Formula.h"

#include "Engine/Core/Text.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cctype>
#include <cmath>
#include <format>
#include <numbers>

namespace Engine
{

namespace
{

constexpr int s_Deepest = 100; // Brackets in brackets, so that no text can use up the stack.

struct Function
{
	const char* Name;
	uint8_t Least, Most;
	const char* Takes;
	float (*Run)(const float* in, size_t count);
};

constexpr float s_Pi = std::numbers::pi_v<float>;

// Angles are degrees, as everywhere.
constexpr Function s_Functions[] = {
	{"abs", 1, 1, "number", [](const float* in, size_t) { return std::abs(in[0]); }},
	{"min", 2, 3, "a, b", [](const float* in, size_t count) { return *std::min_element(in, in + count); }},
	{"max", 2, 3, "a, b", [](const float* in, size_t count) { return *std::max_element(in, in + count); }},
	{"clamp", 3, 3, "number, low, high",
		[](const float* in, size_t) { return std::min(std::max(in[0], in[1]), std::max(in[1], in[2])); }},
	{"lerp", 3, 3, "a, b, share", [](const float* in, size_t) { return in[0] + (in[1] - in[0]) * in[2]; }},
	{"floor", 1, 1, "number", [](const float* in, size_t) { return std::floor(in[0]); }},
	{"ceil", 1, 1, "number", [](const float* in, size_t) { return std::ceil(in[0]); }},
	{"round", 1, 1, "number", [](const float* in, size_t) { return std::round(in[0]); }},
	{"sign", 1, 1, "number", [](const float* in, size_t) { return float(in[0] > 0) - float(in[0] < 0); }},
	{"sqrt", 1, 1, "number", [](const float* in, size_t) { return std::sqrt(in[0]); }},
	{"exp", 1, 1, "number", [](const float* in, size_t) { return std::exp(in[0]); }},
	{"log", 1, 1, "number", [](const float* in, size_t) { return std::log(in[0]); }},
	{"sin", 1, 1, "degrees", [](const float* in, size_t) { return std::sin(in[0] * s_Pi / 180); }},
	{"cos", 1, 1, "degrees", [](const float* in, size_t) { return std::cos(in[0] * s_Pi / 180); }},
	{"tan", 1, 1, "degrees", [](const float* in, size_t) { return std::tan(in[0] * s_Pi / 180); }},
	{"atan2", 2, 2, "y, x", [](const float* in, size_t) { return std::atan2(in[0], in[1]) * 180 / s_Pi; }},
};
constexpr const char* s_Words[] = {"and", "or", "not", "if", "then", "elseif", "else", "true", "false", "pi"};

bool IsLetter(char c)
{
	return std::isalpha(static_cast<unsigned char>(c)) || c == '_';
}
bool IsNameLetter(char c)
{
	return IsLetter(c) || std::isdigit(static_cast<unsigned char>(c));
}

bool IsKnownWord(std::string_view name)
{
	return std::ranges::any_of(s_Words, [&](const char* word) { return IsSameName(word, name); }) ||
		   std::ranges::any_of(s_Functions, [&](const Function& one) { return IsSameName(one.Name, name); });
}

struct Token
{
	enum class Sort : uint8_t
	{
		End,
		Number,
		Word,
		Sign,
	};
	Sort What = Sort::End;
	std::string_view Text;
	size_t At = 0;
	float Value = 0;
};

const char* SortName(FormulaSort sort)
{
	return sort == FormulaSort::Number ? "a number" : "on or off";
}

} // namespace

// Goes down from what binds least to what binds most, and writes the steps on its way back up.
class FormulaReader
{
public:
	FormulaReader(std::string_view text, std::span<const FormulaName> names)
		: m_Text(text),
		  m_Names(names)
	{
	}

	Result<Formula> Read()
	{
		Next();
		if (m_Token.What == Token::Sort::End && !m_Error)
			return Error{"nothing is written here"};
		m_Formula.m_Gives = Whole(0);
		if (!m_Error && m_Token.What != Token::Sort::End)
			Fail(m_Token.Text == ")" ? "there is a ) without its ("
									 : std::format("'{}' cannot follow here", m_Token.Text));
		if (m_Error)
			return *m_Error;
		return std::move(m_Formula);
	}

private:
	using Do = Formula::Do;
	using Sort = FormulaSort;

	void Fail(const std::string& message) { FailAt(m_Token.At, message); }
	void FailAt(size_t at, const std::string& message)
	{
		if (!m_Error) // Only the first: the others follow from it.
			m_Error = Error{std::format("{} (at character {})", message, at + 1)};
		m_Token = {.At = at};
	}

	void Next()
	{
		if (m_Error)
			return;
		while (m_At < m_Text.size() && std::isspace(static_cast<unsigned char>(m_Text[m_At])))
			m_At++;
		m_Token = {.At = m_At};
		if (m_At >= m_Text.size())
			return;
		const size_t from = m_At;
		const char c = m_Text[from];
		const auto isDigit = [&](size_t at)
		{ return at < m_Text.size() && std::isdigit(static_cast<unsigned char>(m_Text[at])); };
		if (isDigit(from) || (c == '.' && isDigit(from + 1)))
		{
			while (isDigit(m_At) || (m_At < m_Text.size() && m_Text[m_At] == '.'))
				m_At++;
			m_Token.What = Token::Sort::Number;
			m_Token.Text = m_Text.substr(from, m_At - from);
			const std::optional<double> value =
				ParseReal(m_Token.Text.front() == '.' ? "0" + std::string(m_Token.Text) : std::string(m_Token.Text));
			if (!value)
				return Fail(std::format("'{}' is no number", m_Token.Text));
			m_Token.Value = static_cast<float>(*value);
			return;
		}
		if (IsLetter(c))
		{
			while (m_At < m_Text.size() && IsNameLetter(m_Text[m_At]))
				m_At++;
			m_Token.What = Token::Sort::Word;
			m_Token.Text = m_Text.substr(from, m_At - from);
			return;
		}
		m_Token.What = Token::Sort::Sign;
		for (const std::string_view sign : {"==", "~=", "!=", "<=", ">=", "&&", "||"})
			if (m_Text.substr(from).starts_with(sign))
			{
				m_At += sign.size();
				m_Token.Text = sign;
				return;
			}
		if (std::string_view("+-*/%^()<>,!").find(c) == std::string_view::npos)
			return Fail(c == '='                              ? "to compare two things takes =="
						: static_cast<unsigned char>(c) < 128 ? std::format("'{}' means nothing here", c)
															  : "this letter means nothing here");
		m_At++;
		m_Token.Text = m_Text.substr(from, 1);
	}

	bool IsWord(std::string_view word) const
	{
		return m_Token.What == Token::Sort::Word && IsSameName(m_Token.Text, word);
	}
	bool IsSign(std::string_view sign) const { return m_Token.What == Token::Sort::Sign && m_Token.Text == sign; }
	bool Takes(std::string_view sign)
	{
		if (!IsSign(sign))
			return false;
		Next();
		return true;
	}
	bool TakesWord(std::string_view word)
	{
		if (!IsWord(word))
			return false;
		Next();
		return true;
	}

	void Put(Do what, int taken, float value = 0, uint16_t which = 0, uint8_t count = 0)
	{
		m_Formula.m_Steps.push_back({what, count, which, value});
		m_High += 1 - taken;
		m_Formula.m_Highest = std::max(m_Formula.m_Highest, static_cast<size_t>(std::max(m_High, 0)));
	}

	void Want(Sort is, Sort wanted, size_t at, std::string_view sign)
	{
		if (is == wanted || m_Error)
			return;
		FailAt(at,
			wanted == Sort::Switch
				? std::format(
					  "{} needs something that is on or off, and this is a number: compare it, as in Speed > 0", sign)
				: std::format(
					  "{} needs a number, and this is on or off: write if ... then 1 else 0 to make one of it", sign));
	}

	Sort Whole(int depth) // if ... then ... else ..., or what stands alone.
	{
		if (depth > s_Deepest)
		{
			Fail("there are too many brackets in each other");
			return Sort::Number;
		}
		if (!TakesWord("if"))
			return Either(depth);
		size_t at = m_Token.At;
		Want(Whole(depth + 1), Sort::Switch, at, "if");
		if (!TakesWord("then"))
			Fail("after if and its condition comes then");
		const Sort first = Whole(depth + 1);
		Sort second = Sort::Number;
		at = m_Token.At;
		if (IsWord("elseif")) // As if a new one began here.
		{
			m_Token.Text = "if";
			second = Whole(depth + 1);
		}
		else if (TakesWord("else"))
			second = Whole(depth + 1);
		else
			Fail("an if needs an else: what it is when the condition does not hold");
		if (first != second && !m_Error)
			FailAt(at, std::format("after then it is {}, so after else it has to be that too", SortName(first)));
		Put(Do::Choose, 3);
		return first;
	}

	Sort Either(int depth)
	{
		size_t at = m_Token.At;
		Sort left = Both(depth);
		while (IsWord("or") || IsSign("||"))
		{
			Want(left, Sort::Switch, at, "or");
			Next();
			at = m_Token.At;
			Want(Both(depth), Sort::Switch, at, "or");
			Put(Do::Or, 2);
			left = Sort::Switch;
		}
		return left;
	}

	Sort Both(int depth)
	{
		size_t at = m_Token.At;
		Sort left = Not(depth);
		while (IsWord("and") || IsSign("&&"))
		{
			Want(left, Sort::Switch, at, "and");
			Next();
			at = m_Token.At;
			Want(Not(depth), Sort::Switch, at, "and");
			Put(Do::And, 2);
			left = Sort::Switch;
		}
		return left;
	}

	Sort Not(int depth)
	{
		if (depth > s_Deepest)
		{
			Fail("there are too many brackets in each other");
			return Sort::Switch;
		}
		if (!TakesWord("not") && !Takes("!"))
			return Comparison(depth);
		const size_t at = m_Token.At;
		Want(Not(depth + 1), Sort::Switch, at, "not");
		Put(Do::Not, 1);
		return Sort::Switch;
	}

	Sort Comparison(int depth)
	{
		size_t at = m_Token.At;
		const Sort left = Sum(depth);
		constexpr std::pair<std::string_view, Do> signs[] = {{"==", Do::Equal}, {"~=", Do::Different},
			{"!=", Do::Different}, {"<", Do::Less}, {"<=", Do::AtMost}, {">", Do::More}, {">=", Do::AtLeast}};
		const auto sign = std::ranges::find_if(signs, [&](const auto& one) { return IsSign(one.first); });
		if (sign == std::end(signs))
			return left;
		const bool isAlike = sign->second == Do::Equal || sign->second == Do::Different;
		if (!isAlike)
			Want(left, Sort::Number, at, sign->first);
		Next();
		at = m_Token.At;
		const Sort right = Sum(depth);
		if (!isAlike)
			Want(right, Sort::Number, at, sign->first);
		else if (left != right && !m_Error)
			FailAt(at, std::format("{} is compared with something that is {}", SortName(right), SortName(left)));
		Put(sign->second, 2);
		if (std::ranges::any_of(signs, [&](const auto& one) { return IsSign(one.first); }))
			Fail("only two things can be compared at a time: write a < b and b < c");
		return Sort::Switch;
	}

	Sort Sum(int depth)
	{
		size_t at = m_Token.At;
		Sort left = Product(depth);
		while (IsSign("+") || IsSign("-"))
		{
			const bool isMinus = IsSign("-");
			Want(left, Sort::Number, at, m_Token.Text);
			Next();
			at = m_Token.At;
			Want(Product(depth), Sort::Number, at, isMinus ? "-" : "+");
			Put(isMinus ? Do::Subtract : Do::Add, 2);
			left = Sort::Number;
		}
		return left;
	}

	Sort Product(int depth)
	{
		size_t at = m_Token.At;
		Sort left = Minus(depth);
		while (IsSign("*") || IsSign("/") || IsSign("%"))
		{
			const std::string_view sign = m_Token.Text;
			Want(left, Sort::Number, at, sign);
			Next();
			at = m_Token.At;
			Want(Minus(depth), Sort::Number, at, sign);
			Put(sign == "*" ? Do::Multiply : sign == "/" ? Do::Divide : Do::Remainder, 2);
			left = Sort::Number;
		}
		return left;
	}

	Sort Minus(int depth)
	{
		if (depth > s_Deepest)
		{
			Fail("there are too many brackets in each other");
			return Sort::Number;
		}
		if (!Takes("-"))
			return Power(depth);
		const size_t at = m_Token.At;
		Want(Minus(depth + 1), Sort::Number, at, "-");
		Put(Do::Negate, 1);
		return Sort::Number;
	}

	Sort Power(int depth)
	{
		size_t at = m_Token.At;
		const Sort left = Single(depth);
		if (!IsSign("^"))
			return left;
		Want(left, Sort::Number, at, "^");
		Next();
		at = m_Token.At;
		Want(Minus(depth + 1), Sort::Number, at, "^"); // From the right: 2 ^ 3 ^ 2 is 2 ^ 9.
		Put(Do::Power, 2);
		return Sort::Number;
	}

	Sort Single(int depth)
	{
		if (m_Error)
			return Sort::Number;
		const Token token = m_Token;
		if (token.What == Token::Sort::Number)
		{
			Next();
			Put(Do::Constant, 0, token.Value);
			return Sort::Number;
		}
		if (Takes("("))
		{
			const Sort inside = Whole(depth + 1);
			if (!Takes(")") && !m_Error)
				FailAt(token.At, "this ( has no )");
			return inside;
		}
		if (token.What != Token::Sort::Word)
		{
			Fail(token.What == Token::Sort::End ? "something is missing at the end"
												: std::format("something is missing before '{}'", token.Text));
			return Sort::Number;
		}
		for (size_t i = 0; i < m_Names.size(); i++)
			if (IsSameName(m_Names[i].Name, token.Text))
			{
				if (m_Names[i].Sort == Sort::Vec3 || m_Names[i].Sort == Sort::Quat)
				{
					Fail(std::format("'{}' is a {}, and formulas only work with numbers and switches", m_Names[i].Name,
						m_Names[i].Sort == Sort::Vec3 ? "Vec3" : "Quat"));
					return Sort::Number;
				}
				Next();
				Put(Do::Name, 0, 0, static_cast<uint16_t>(i));
				return m_Names[i].Sort;
			}
		if (IsWord("true") || IsWord("false") || IsWord("pi"))
		{
			const bool isPi = IsWord("pi");
			Put(Do::Constant, 0, isPi ? s_Pi : float(IsWord("true")));
			Next();
			return isPi ? Sort::Number : Sort::Switch;
		}
		for (size_t i = 0; i < std::size(s_Functions); i++)
			if (IsSameName(s_Functions[i].Name, token.Text))
				return Call(i, depth);
		if (IsKnownWord(token.Text))
			Fail(std::format("something is missing before '{}'", token.Text));
		else
		{
			std::vector<std::string> known;
			for (const FormulaName& name : m_Names)
				if (name.Sort != Sort::Vec3 && name.Sort != Sort::Quat)
					known.push_back(name.Name);
			std::string message = std::format("there is no parameter '{}'.{}", token.Text, Suggest(token.Text, known));
			if (message.ends_with('.'))
				message.pop_back();
			Fail(message);
		}
		return Sort::Number;
	}

	Sort Call(size_t which, int depth)
	{
		const Function& function = s_Functions[which];
		const size_t begin = m_Token.At;
		Next();
		if (!Takes("("))
		{
			FailAt(begin, std::format("{} needs brackets: {}({})", function.Name, function.Name, function.Takes));
			return Sort::Number;
		}
		size_t count = 0;
		do
		{
			const size_t at = m_Token.At;
			Want(Whole(depth + 1), Sort::Number, at, function.Name);
			count++;
		} while (!m_Error && Takes(","));
		if (!Takes(")"))
			Fail(std::format("{}( has no )", function.Name));
		if (!m_Error && (count < function.Least || count > function.Most))
			FailAt(begin,
				std::format("{} takes {}({}), not {} of them", function.Name, function.Name, function.Takes, count));
		if (!m_Error)
			Put(Do::Function, static_cast<int>(count), 0, static_cast<uint16_t>(which), static_cast<uint8_t>(count));
		return Sort::Number;
	}

	std::string_view m_Text;
	std::span<const FormulaName> m_Names;
	size_t m_At = 0;
	Token m_Token;
	Formula m_Formula;
	int m_High = 0;
	std::optional<Error> m_Error;
};

Result<Formula> Formula::Read(std::string_view text, std::span<const FormulaName> names)
{
	return FormulaReader(text, names).Read();
}

bool Formula::Uses(size_t name) const
{
	return std::ranges::any_of(m_Steps, [&](const Step& step) { return step.What == Do::Name && step.Which == name; });
}

float Formula::Run(std::span<const float> values) const
{
	std::array<float, 32> few;
	std::vector<float> many;
	float* pile = few.data();
	if (m_Highest > few.size())
	{
		many.resize(m_Highest);
		pile = many.data();
	}
	size_t high = 0;
	for (const Step& step : m_Steps)
	{
		const auto two = [&](auto work)
		{
			high--;
			pile[high - 1] = static_cast<float>(work(pile[high - 1], pile[high]));
		};
		switch (step.What)
		{
		case Do::Constant:
			pile[high++] = step.Value;
			break;
		case Do::Name:
			pile[high++] = step.Which < values.size() ? values[step.Which] : 0;
			break;
		case Do::Add:
			two([](float a, float b) { return a + b; });
			break;
		case Do::Subtract:
			two([](float a, float b) { return a - b; });
			break;
		case Do::Multiply:
			two([](float a, float b) { return a * b; });
			break;
		case Do::Divide:
			two([](float a, float b) { return b != 0 ? a / b : 0; });
			break;
		case Do::Remainder: // As a clock has it: never below 0.
			two([](float a, float b) { return b != 0 ? a - b * std::floor(a / b) : 0; });
			break;
		case Do::Power:
			two([](float a, float b) { return std::pow(a, b); });
			break;
		case Do::Negate:
			pile[high - 1] = -pile[high - 1];
			break;
		case Do::Not:
			pile[high - 1] = float(pile[high - 1] == 0);
			break;
		case Do::Equal:
			two([](float a, float b) { return a == b; });
			break;
		case Do::Different:
			two([](float a, float b) { return a != b; });
			break;
		case Do::Less:
			two([](float a, float b) { return a < b; });
			break;
		case Do::AtMost:
			two([](float a, float b) { return a <= b; });
			break;
		case Do::More:
			two([](float a, float b) { return a > b; });
			break;
		case Do::AtLeast:
			two([](float a, float b) { return a >= b; });
			break;
		case Do::And:
			two([](float a, float b) { return a != 0 && b != 0; });
			break;
		case Do::Or:
			two([](float a, float b) { return a != 0 || b != 0; });
			break;
		case Do::Choose:
			high -= 2;
			pile[high - 1] = pile[high - 1] != 0 ? pile[high] : pile[high + 1];
			break;
		case Do::Function:
			high -= step.Count - size_t(1);
			pile[high - 1] = s_Functions[step.Which].Run(pile + high - 1, step.Count);
			break;
		}
		if (!std::isfinite(pile[high - 1]))
			pile[high - 1] = 0;
	}
	assert(high == 1);
	return pile[0];
}

// ---------------------------------------------------------------------------------------------------------------------

Result<void> CheckFormulaName(std::string_view name)
{
	if (name.empty())
		return Error{"it needs a name"};
	if (!IsLetter(name.front()) || !std::ranges::all_of(name, IsNameLetter))
		return Error{std::format(
			"'{}' cannot be a name: that is a letter and then letters, digits and _, so that formulas can use it",
			name)};
	if (IsKnownWord(name))
		return Error{std::format("'{}' cannot be a name: it means something in formulas already", name)};
	return {};
}

std::string RenameInFormula(std::string_view text, std::string_view from, std::string_view to)
{
	std::string out;
	for (size_t at = 0; at < text.size();)
	{
		if (!IsNameLetter(text[at]))
		{
			out += text[at++];
			continue;
		}
		const size_t begin = at;
		while (at < text.size() && IsNameLetter(text[at]))
			at++;
		const std::string_view word = text.substr(begin, at - begin);
		out += IsSameName(word, from) ? to : word;
	}
	return out;
}

std::vector<std::string> FormulaFunctions()
{
	std::vector<std::string> all;
	for (const Function& function : s_Functions)
		all.push_back(std::format("{}({})", function.Name, function.Takes));
	return all;
}

} // namespace Engine
