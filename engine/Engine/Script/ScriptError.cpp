#include "Engine/Script/ScriptError.h"

#include <format>

namespace Engine
{

std::string ScriptError::Describe() const
{
	std::string out = What.Describe();
	for (const ScriptPlace& place : Trace)
		out += place.File.empty() ? std::format("\n    {}", place.Function)
								  : std::format("\n    {}:{}: {}", place.File, place.Line, place.Function);
	return out;
}

Json ScriptError::ToAnswer() const
{
	Json out = Json::MakeObject({{"Message", What.Message}});
	if (!What.File.empty())
		out.Set("File", What.File);
	if (What.Line > 0)
		out.Set("Line", What.Line);
	if (!Trace.empty())
	{
		Json trace = Json::MakeArray();
		for (const ScriptPlace& place : Trace)
		{
			Json at = Json::MakeObject({{"Function", place.Function}});
			if (!place.File.empty())
			{
				at.Set("File", place.File);
				at.Set("Line", place.Line);
			}
			trace.Append(std::move(at));
		}
		out.Set("Trace", std::move(trace));
	}
	return out;
}

} // namespace Engine
