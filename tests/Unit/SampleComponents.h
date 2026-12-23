#pragma once
// Components that only the tests know, with a field of every type there is.
#include "Engine/Reflect/Type.h"
#include "Engine/World/ComponentRegistry.h"
#include "Engine/World/World.h"

#include <doctest/doctest.h>

namespace Engine::Samples
{

enum class Mood : int8_t
{
	Calm,
	Angry,
	Sleepy = -3,
};
inline void Describe(EnumBuilder<Mood>& type)
{
	type.Name("Mood").Value("Calm", Mood::Calm).Value("Angry", Mood::Angry).Value("Sleepy", Mood::Sleepy);
}

struct Key
{
	float Time = 0;
	vec2 Value{0.0f};
};
inline void Describe(StructBuilder<Key>& type)
{
	type.Name("Key").Field("Time", &Key::Time, {.Min = 0}).Field("Value", &Key::Value);
}

struct Everything
{
	bool IsOn = true;
	int Number = 7;
	uint8_t Small = 0;
	float Real = 0.1f;
	double Precise = 0.1;
	std::string Text = "hello";
	vec3 Tint{1, 0.5f, 0};
	vec4 Four{0, 0, 0, 1};
	quat Turn{1, 0, 0, 0};
	EntityId Target;
	AssetId Picture;
	std::vector<AssetId> Pictures;
	Json Extra;
	Mood Feeling = Mood::Calm;
	std::vector<Key> Keys;
	std::vector<std::string> Words;
};
inline void Describe(StructBuilder<Everything>& type)
{
	type.Name("Everything").Note("Has a field of each type");
	type.Field("IsOn", &Everything::IsOn);
	type.Field("Number", &Everything::Number, {.Min = -10, .Max = 10});
	type.Field("Small", &Everything::Small);
	type.Field("Real", &Everything::Real, {.Note = "How far", .Unit = "m", .Min = 0});
	type.Field("Precise", &Everything::Precise);
	type.Field("Text", &Everything::Text);
	type.Field("Tint", &Everything::Tint, {.Min = 0, .IsColor = true});
	type.Field("Four", &Everything::Four);
	type.Field("Turn", &Everything::Turn);
	type.Field("Target", &Everything::Target);
	type.Field("Picture", &Everything::Picture, {.AssetKind = "Texture"});
	type.Field("Pictures", &Everything::Pictures, {.AssetKind = "Texture"});
	type.Field("Extra", &Everything::Extra);
	type.Field("Feeling", &Everything::Feeling);
	type.Field("Keys", &Everything::Keys);
	type.Field("Words", &Everything::Words);
}

struct Health
{
	int Points = 100;
	int Most = 100;
};
inline void Describe(StructBuilder<Health>& type)
{
	type.Name("Health").Version(3);
	type.Field("Points", &Health::Points, {.Min = 0});
	type.Field("Most", &Health::Most, {.Min = 1});
	type.Upgrade(1,
		[](Json& data) // Version 1 called it Amount.
		{
			if (const Json* amount = data.Find("Amount"))
			{
				data.Set("Points", *amount);
				data.Remove("Amount");
			}
		});
	type.Upgrade(2, [](Json& data)
		{ data.Set("Most", data.Find("Points") ? *data.Find("Points") : Json(100)); }); // Version 2 had no upper limit.
	type.Check(
		[](const Health& health) -> Result<void>
		{
			if (health.Points > health.Most)
				return Error{"Points must not be above Most"};
			return {};
		});
}

struct Marker
{
};
inline void Describe(StructBuilder<Marker>& type)
{
	type.Name("Marker");
}

inline void Register(ComponentRegistry& registry)
{
	REQUIRE(registry.Add<Everything>().IsOk());
	REQUIRE(registry.Add<Health>().IsOk());
	REQUIRE(registry.Add<Marker>().IsOk());
}

} // namespace Engine::Samples
