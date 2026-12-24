// Vectors, rotations, colours, and what Lua's math lacks.
#include "Engine/Script/ScriptBind.h"

#include <algorithm>
#include <format>

namespace Engine
{

namespace
{

// Vec3(1, 2, 3), Vec3(2) for the same three times, Vec3() for none.
template <int N>
LuaVector MakeVector(std::initializer_list<std::optional<float>> numbers)
{
	LuaVector out;
	out.Count = N;
	const auto given = std::ranges::count_if(numbers, [](const auto& number) { return number.has_value(); });
	const std::optional<float>* number = numbers.begin();
	if (given == 1 && *number)
		out.Value = vec4(**number);
	else if (given == N)
		for (int i = 0; i < N; i++)
			out.Value[i] = *number[i];
	else if (given != 0)
		FailScript(std::format("wants {} numbers, or one for all of them", N));
	return out;
}

void ExpectSame(const LuaVector& a, const LuaVector& b)
{
	if (a.Count != b.Count)
		FailScript(std::format("one is a Vec{}, the other a Vec{}", a.Count, b.Count));
}

LuaVector Like(const LuaVector& vector, const vec4& value)
{
	LuaVector out = vector;
	out.Value = value;
	return out;
}

float LengthOf(const LuaVector& vector) // What it does not have is 0.
{
	return glm::length(vector.Value);
}

vec3 DirectionOf(const vec3& vector)
{
	const float length = glm::length(vector);
	return length > 1e-12f ? vector / length : vec3(0.0f);
}

} // namespace

void AddMathApi(ApiBuilder& api)
{
	api.Globals("They belong to no table. Vectors and colours are like numbers: never changed, only replaced");
	api.Function("Vec2", {"x", "y"}, "Two numbers. Vec2(1) is Vec2(1, 1), Vec2() is Vec2(0, 0).",
		[](std::optional<float> x, std::optional<float> y) { return vec2(MakeVector<2>({x, y}).Value); });
	api.Function("Vec3", {"x", "y", "z"}, "Three numbers: a place or a direction. +y is up, -z is ahead.",
		[](std::optional<float> x, std::optional<float> y, std::optional<float> z)
		{ return vec3(MakeVector<3>({x, y, z}).Value); });
	api.Function("Vec4", {"x", "y", "z", "w"}, "Four numbers.",
		[](std::optional<float> x, std::optional<float> y, std::optional<float> z, std::optional<float> w)
		{ return MakeVector<4>({x, y, z, w}).Value; });
	api.Function("Color", {"r", "g", "b", "a"},
		"Linear red, green and blue from 0 to 1, and opacity if a fourth number is given: a Vec3 or a Vec4 that "
		"Details shows as a colour.",
		[](float r, float g, float b, std::optional<float> a)
		{
			LuaVector out;
			out.IsColor = true;
			out.Count = a ? 4 : 3;
			out.Value = vec4(r, g, b, a.value_or(0.0f));
			return out;
		});

	api.Object("Vector",
		"Vec2, Vec3 and Vec4. Their numbers are x, y, z and w, or r, g, b and a. They are added and subtracted, "
		"multiplied and divided number by number, or by one number for all; -v and == work too");
	api.Function("With", {"changes"}, "The same with some numbers replaced: position:With{ y = 0 }.",
		[](ScriptCall& call, LuaVector* self, LuaTable changes)
		{
			LuaVector out = *self;
			lua_State* L = call.L;
			lua_pushnil(L);
			while (lua_next(L, changes.Index))
			{
				static constexpr std::string_view s_Names = "xyzwrgba";
				const std::string name = lua_type(L, -2) == LUA_TSTRING ? lua_tostring(L, -2) : "";
				const size_t at = name.size() == 1 ? s_Names.find(name) : std::string_view::npos;
				if (at == std::string_view::npos || static_cast<int>(at % 4) >= self->Count)
					FailScript(std::format("a Vec{} has no {}", self->Count, name.empty() ? DescribeAt(L, -2) : name));
				if (lua_type(L, -1) != LUA_TNUMBER)
					FailScript(std::format("{} has to be a number, not {}", name, DescribeAt(L, -1)));
				out.Value[static_cast<int>(at % 4)] = static_cast<float>(lua_tonumber(L, -1));
				lua_pop(L, 1);
			}
			return out;
		});
	api.Function("Length", {}, "How long it is.", [](LuaVector* self) { return LengthOf(*self); });
	api.Function("Normalized", {}, "The same direction with a length of 1. Of no length it stays as it is.",
		[](LuaVector* self)
		{
			const float length = LengthOf(*self);
			return length > 1e-12f ? Like(*self, self->Value / length) : *self;
		});
	api.Function("Distance", {"other"}, "How far it is to another place.",
		[](LuaVector* self, LuaVector* other)
		{
			ExpectSame(*self, *other);
			return glm::distance(self->Value, other->Value);
		});
	api.Function("Dot", {"other"}, "The dot product.",
		[](LuaVector* self, LuaVector* other)
		{
			ExpectSame(*self, *other);
			return glm::dot(self->Value, other->Value);
		});
	api.Function("Cross", {"other"}, "The cross product of two Vec3: at right angles to both.",
		[](const vec3& self, const vec3& other) { return glm::cross(self, other); });
	api.Function("Mix", {"other", "share"}, "What lies between the two: 0 is this one, 1 the other.",
		[](LuaVector* self, LuaVector* other, float share)
		{
			ExpectSame(*self, *other);
			return Like(*self, glm::mix(self->Value, other->Value, share));
		});
	api.Function("Towards", {"other", "step"}, "Moved this far towards the other, but not beyond it.",
		[](LuaVector* self, LuaVector* other, float step)
		{
			ExpectSame(*self, *other);
			const vec4 way = other->Value - self->Value;
			const float length = glm::length(way);
			return Like(*self, length <= step || length == 0 ? other->Value : self->Value + way / length * step);
		});
	api.Function("Limited", {"length"}, "The same, but no longer than this.",
		[](LuaVector* self, float length)
		{
			const float now = LengthOf(*self);
			return now > length && now > 0 ? Like(*self, self->Value / now * std::max(length, 0.0f)) : *self;
		});

	api.Object("Rotation",
		"How something is turned. a * b turns by b first and then by a; rotation * Vec3 turns a direction. All angles "
		"are in degrees");
	api.Static("Degrees", {"x", "y", "z"}, "Around x (up and down), y (to the left) and z (tilt), as Details shows it.",
		[](float x, float y, float z) { return FromEulerDegrees({x, y, z}); });
	api.Static("Around", {"axis", "degrees"}, "Around an axis of any length.",
		[](const vec3& axis, float degrees)
		{
			const vec3 direction = DirectionOf(axis);
			return direction == vec3(0.0f) ? quat(1, 0, 0, 0) : glm::angleAxis(glm::radians(degrees), direction);
		});
	api.Static("Look", {"direction"}, "So that what looks ahead, along -z, looks into this direction.",
		[](const vec3& direction)
		{ return DirectionOf(direction) == vec3(0.0f) ? quat(1, 0, 0, 0) : LookRotation(direction); });
	api.Function("ToDegrees", {}, "The three angles, as Rotation.Degrees takes them.",
		[](const quat& self) { return ToEulerDegrees(self); });
	api.Function("Inverse", {}, "The way back.", [](const quat& self) { return glm::conjugate(self); });
	api.Function("Angle", {"other"}, "How many degrees lie between the two.", [](const quat& self, const quat& other)
		{ return glm::degrees(2 * std::acos(std::min(std::abs(glm::dot(self, other)), 1.0f))); });
	api.Function("Mix", {"other", "share"},
		"What lies between the two, the shorter way round: 0 is this one, 1 the other.",
		[](const quat& self, const quat& other, float share) { return MixRotations(self, other, share); });
	api.Function("Towards", {"other", "degrees"}, "Turned this far towards the other, but not beyond it.",
		[](const quat& self, const quat& other, float degrees)
		{
			const float between = glm::degrees(2 * std::acos(std::min(std::abs(glm::dot(self, other)), 1.0f)));
			return between <= degrees || between < 1e-4f ? other
														 : MixRotations(self, other, std::max(degrees, 0.0f) / between);
		});

	api.Table("math", "Lua's own, and these");
	api.Function("clamp", {"value", "least", "most"}, "The value, but not less and not more than these.",
		[](double value, double least, double most) { return std::max(least, std::min(value, most)); });
	api.Function("mix", {"from", "to", "share"}, "What lies between the two: 0 is the first, 1 the second.",
		[](double from, double to, double share) { return from + (to - from) * share; });
	api.Function("towards", {"from", "to", "step"}, "Moved this far towards the second, but not beyond it.",
		[](double from, double to, double step)
		{ return std::abs(to - from) <= step ? to : from + (to > from ? step : -step); });
	api.Function("round", {"value"}, "The nearest whole number.",
		[](double value) { return static_cast<int64_t>(std::clamp(std::round(value), -9e18, 9e18)); });
	api.Function("sign", {"value"}, "-1, 0 or 1.", [](double value) { return (value > 0) - (value < 0); });
}

} // namespace Engine
