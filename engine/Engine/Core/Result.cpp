#include "Engine/Core/Result.h"

namespace Engine
{

std::string Error::Describe() const
{
	if (File.empty())
		return Message;
	std::string text = File;
	if (Line > 0)
		text += ":" + std::to_string(Line);
	if (Line > 0 && Column > 0)
		text += ":" + std::to_string(Column);
	return text + ": " + Message;
}

} // namespace Engine
