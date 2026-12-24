#pragma once
// The values of one script as a struct, for everything that works with described structs: the rows in Details, paths
// such as "Start.x". Its type is made while the program runs, out of what the script says.
#include "Engine/Script/Script.h"

#include <cstddef>
#include <deque>
#include <memory>
#include <vector>

namespace Engine
{

class ScriptForm
{
public:
	explicit ScriptForm(std::vector<ScriptValueInfo> values);
	ScriptForm(const ScriptForm&) = delete; // What was filled in leads here.
	ScriptForm& operator=(const ScriptForm&) = delete;

	const std::vector<ScriptValueInfo>& Values() const { return m_Values; }
	// Cannot be made by itself, as an AnyValue: Fill makes one.
	const Type& Description() const { return m_Type; }

	struct Free
	{
		const ScriptForm* From;
		void operator()(std::byte* data) const;
	};
	using Filled = std::unique_ptr<std::byte, Free>;
	// What is set there, and for the rest what the script says itself. Null: only that.
	Filled Fill(const ScriptUse* use) const;

private:
	std::vector<ScriptValueInfo> m_Values;
	std::deque<Type> m_Choices; // An enum for each value that is a choice.
	Type m_Type;
};

} // namespace Engine
