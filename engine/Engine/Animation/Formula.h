#pragma once
// A line of maths with the parameters of an Animation Graph in it, as in "Speed > 0.1 and not Crouching". It is read
// once, checked, and then worked out as often as it is needed.
//
// Numbers and switches are kept apart, so that a mistake is found when it is written and not while the game is played.
#include "Engine/Core/Result.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Engine
{

enum class FormulaSort : uint8_t
{
	Number,
	Switch, // On or off: 1 or 0.
	Vec3,   // These two are known, and refused: formulas work out single numbers.
	Quat,
};

struct FormulaName // Something it may speak of.
{
	std::string Name;
	FormulaSort Sort = FormulaSort::Number;
};

class Formula
{
public:
	// `names`: what it may speak of, whatever the case. The message of an error says where in the text it is.
	static Result<Formula> Read(std::string_view text, std::span<const FormulaName> names);

	// `values`: of the names, in their order. A switch is on if it is not 0. What cannot be worked out, as one through
	// 0, is 0.
	float Run(std::span<const float> values) const;
	FormulaSort Gives() const { return m_Gives; }
	bool Uses(size_t name) const;

private:
	friend class FormulaReader;
	enum class Do : uint8_t
	{
		Constant,
		Name,
		Add,
		Subtract,
		Multiply,
		Divide,
		Remainder,
		Power,
		Negate,
		Not,
		Equal,
		Different,
		Less,
		AtMost,
		More,
		AtLeast,
		And,
		Or,
		Choose, // The second if the first is on, else the third.
		Function,
	};
	struct Step // Takes what it needs from the pile and puts what comes out back on it.
	{
		Do What = Do::Constant;
		uint8_t Count = 0; // Of what a function takes.
		uint16_t Which = 0;
		float Value = 0;
	};

	std::vector<Step> m_Steps;
	size_t m_Highest = 0; // The pile, at most.
	FormulaSort m_Gives = FormulaSort::Number;
};

// Whether something may be called that: a letter, then letters, digits and _, and no word that formulas know already.
Result<void> CheckFormulaName(std::string_view name);
// The same text with another name in the places of `from`, whatever its case.
std::string RenameInFormula(std::string_view text, std::string_view from, std::string_view to);
std::vector<std::string> FormulaFunctions(); // "clamp(value, low, high)"

} // namespace Engine
