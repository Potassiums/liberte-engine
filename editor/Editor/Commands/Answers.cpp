#include "Editor/Commands/Answers.h"

namespace Engine::Editor
{

Json ToAnswer(const Error& error)
{
	Json out = Json::MakeObject({{"Message", error.Message}});
	if (!error.File.empty())
		out.Set("File", error.File);
	if (!error.File.empty() && error.Line > 0) // Else it is a line of the command's own arguments.
	{
		out.Set("Line", error.Line);
		out.Set("Column", error.Column);
	}
	return out;
}

Json ToAnswer(const std::vector<Error>& errors)
{
	Json out = Json::MakeArray();
	for (const Error& error : errors)
		out.Append(ToAnswer(error));
	return out;
}

} // namespace Engine::Editor
