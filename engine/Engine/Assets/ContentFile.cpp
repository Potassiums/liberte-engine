#include "Engine/Assets/ContentFile.h"

#include "Engine/Core/File.h"
#include "Engine/Core/Json.h"
#include "Engine/Reflect/Value.h"

#include <algorithm>
#include <format>

namespace Engine
{

static constexpr int s_Format = 1;

static std::string InSmallLetters(std::string_view kind)
{
	std::string out(kind);
	std::ranges::transform(out, out.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c; });
	return out;
}

static Result<void> ReadContent(const Json& json, std::string_view kind, const Type& type, void* content)
{
	const auto member = [&](std::string_view name) { return json.Find(name) ? *json.Find(name) : Json(); };
	const std::string name = InSmallLetters(kind);
	if (!json.IsObject() || member("kind") != Json(std::string(kind)))
		return json.ErrorHere(std::format("this is no {} file: \"kind\" has to be \"{}\"", name, kind));
	const Json format = member("format"), version = member("version");
	if (!format.IsInteger() || format.AsInteger() < 1 || format.AsInteger() > s_Format)
		return json.ErrorHere(std::format("\"format\" has to be {}: this program reads no other", s_Format));
	if (!version.IsInteger() || version.AsInteger() < 1 || version.AsInteger() > 1'000'000)
		return json.ErrorHere("\"version\" has to be a whole number of at least 1");
	return FromVersionedJson(type, content, static_cast<int>(version.AsInteger()), member(name), name);
}

Result<void> LoadContentFile(const std::filesystem::path& path, std::string_view kind, const Type& type, void* content)
{
	const Result<Json> json = ReadJsonFile(path);
	if (!json)
		return json.GetError();
	const Result<void> good = ReadContent(*json, kind, type, content);
	if (good)
		return good;
	Error error = good.GetError();
	error.File = PathToUtf8(path);
	return error;
}

Result<void> SaveContentFile(
	const std::filesystem::path& path, std::string_view kind, const Type& type, const void* content)
{
	return WriteJsonFile(path, Json::MakeObject({{"format", s_Format}, {"kind", std::string(kind)},
								   {"version", type.Version}, {InSmallLetters(kind), ToJson(type, content)}}));
}

} // namespace Engine
