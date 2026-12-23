#pragma once
// What commands answer with, in the same words everywhere.
#include "Engine/Core/Json.h"

namespace Engine::Editor
{

inline Result<Json> EmptyOr(const Result<void>& result)
{
	if (!result)
		return result.GetError();
	return Json::MakeObject();
}

// Message, and File, Line and Column as far as they are known.
Json ToAnswer(const Error& error);
Json ToAnswer(const std::vector<Error>& errors);

// An empty text as null.
inline Json TextOrNull(const std::string& text)
{
	return text.empty() ? Json() : Json(text);
}

} // namespace Engine::Editor
