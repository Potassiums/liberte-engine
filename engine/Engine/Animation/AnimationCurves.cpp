#include "Engine/Animation/AnimationCurves.h"

#include "Engine/Assets/ContentFile.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <format>
#include <numbers>
#include <set>

namespace Engine
{

// Curves become straight pieces of this length. Between two of them no joint of a body moves noticeably otherwise.
static constexpr float s_PieceSeconds = 1.0f / 60;

void Describe(EnumBuilder<KeyWay>& type)
{
	type.Name("KeyWay");
	type.Value("Linear", KeyWay::Linear, "straight to the next key");
	type.Value("Constant", KeyWay::Constant, "stays until the next key and jumps there");
	type.Value("Curve", KeyWay::Curve, "along the handles of both keys");
	type.Value("Turn", KeyWay::Turn,
		"of Rotation only, when X, Y and Z have their keys at the same times: the shortest way round, evenly");
	type.Value("Sinusoidal", KeyWay::Sinusoidal, "eased a little; Ease says at which end it is slow");
	type.Value("Quadratic", KeyWay::Quadratic, "eased, the more so from here down to Exponential");
	type.Value("Cubic", KeyWay::Cubic);
	type.Value("Quartic", KeyWay::Quartic);
	type.Value("Quintic", KeyWay::Quintic);
	type.Value("Exponential", KeyWay::Exponential);
	type.Value("Circular", KeyWay::Circular, "eased, with a sudden start or end");
	type.Value("Back", KeyWay::Back, "goes a little too far and comes back");
	type.Value("Bounce", KeyWay::Bounce, "bounces like a ball that is dropped");
	type.Value("Elastic", KeyWay::Elastic, "swings like a spring that is let go");
}

void Describe(EnumBuilder<KeyEase>& type)
{
	type.Name("KeyEase");
	type.Value("Automatic", KeyEase::Automatic, "Out for Back, Bounce and Elastic, In for the others");
	type.Value("In", KeyEase::In, "slow at this key, or bounces there");
	type.Value("Out", KeyEase::Out, "slow at the next key");
	type.Value("InOut", KeyEase::InOut, "slow at both");
}

float Eased(KeyWay way, KeyEase ease, float share)
{
	const float t = std::clamp(share, 0.0f, 1.0f);
	if (way == KeyWay::Constant)
		return t < 1 ? 0.0f : 1.0f;
	if (way == KeyWay::Curve)
		return t * t * (3 - 2 * t);
	if (!IsEased(way) || t == 0 || t == 1)
		return t;
	const auto in = [way](float x) -> float // Slow at the start.
	{
		constexpr float pi = std::numbers::pi_v<float>;
		// Doubles ten times over, from exactly 0.
		const auto growth = [](float at) { return (std::exp2(10 * at) - 1) / 1023; };
		switch (way)
		{
		case KeyWay::Sinusoidal:
			return 1 - std::cos(x * pi / 2);
		case KeyWay::Quadratic:
			return x * x;
		case KeyWay::Cubic:
			return x * x * x;
		case KeyWay::Quartic:
			return x * x * x * x;
		case KeyWay::Quintic:
			return x * x * x * x * x;
		case KeyWay::Exponential:
			return growth(x);
		case KeyWay::Circular:
			return 1 - std::sqrt(1 - x * x);
		case KeyWay::Back:
		{
			constexpr float swing = 1.70158f; // A tenth too far.
			return x * x * ((swing + 1) * x - swing);
		}
		case KeyWay::Bounce:
		{
			// Seen from its end: a fall that takes 1 of 2.75 parts of the time, then arcs of 2, 1 and a half of them,
			// each a quarter as high as the one before.
			constexpr float whole = 2.75f;
			const float at = (1 - x) * whole;
			float middle = 0, half = 1;
			for (const auto& [to, wide] : {std::pair{1.0f, 1.0f}, {2.0f, 0.5f}, {2.5f, 0.25f}, {2.75f, 0.125f}})
				if (at <= to)
				{
					middle = to - (to > 1 ? wide : to);
					half = wide;
					break;
				}
			const float off = at - middle;
			return half * half - off * off;
		}
		default: // Elastic: three and a third swings, each smaller than the next.
			return -growth(x) * std::sin((x - 1.075f) * 2 * pi / 0.3f);
		}
	};
	switch (EaseOf(way, ease))
	{
	case KeyEase::Out:
		return 1 - in(1 - t);
	case KeyEase::InOut:
		return t < 0.5f ? in(2 * t) / 2 : 1 - in(2 - 2 * t) / 2;
	default:
		return in(t);
	}
}

void Describe(EnumBuilder<HandleKind>& type)
{
	type.Name("HandleKind");
	type.Value("AutoClamped", HandleKind::AutoClamped, "smooth, and never beyond the keys beside it");
	type.Value("Auto", HandleKind::Auto, "smooth");
	type.Value("Vector", HandleKind::Vector, "points at the key beside it");
	type.Value("Flat", HandleKind::Flat, "level");
	type.Value("Aligned", HandleKind::Aligned, "laid by hand, in one line with the other handle");
	type.Value("Free", HandleKind::Free, "laid by hand");
}

void Describe(StructBuilder<CurveKey>& type)
{
	type.Name("CurveKey").Note("A key, as in [0.5, 12] or [0.5, 12, \"Curve\"]").Row();
	type.Field("Seconds", &CurveKey::Seconds, {.Unit = "s", .Min = 0, .IsRequired = true});
	type.Field("Value", &CurveKey::Value, {.IsRequired = true});
	type.Field("Way", &CurveKey::Way, {.Note = "How it goes on to the next key"});
	type.Field("In", &CurveKey::In, {.Note = "The handle before the key; matters where a Curve reaches it"});
	type.Field("Out", &CurveKey::Out, {.Note = "The handle after it; matters if its Way is Curve"});
	type.Field("InSeconds", &CurveKey::InSeconds,
		{.Note = "Where the end of an Aligned or Free handle lies, counted from the key", .Unit = "s", .Max = 0});
	type.Field("InValue", &CurveKey::InValue);
	type.Field("OutSeconds", &CurveKey::OutSeconds, {.Unit = "s", .Min = 0});
	type.Field("OutValue", &CurveKey::OutValue);
	type.Field("Ease", &CurveKey::Ease, {.Note = "Matters where Way is one of the eased ones, Sinusoidal to Elastic"});
}

void Describe(StructBuilder<CurvesXyz>& type)
{
	type.Name("CurvesXyz");
	type.Field("X", &CurvesXyz::X);
	type.Field("Y", &CurvesXyz::Y);
	type.Field("Z", &CurvesXyz::Z);
	type.Check(
		[](const CurvesXyz& curves) -> Result<void>
		{
			for (int axis = 0; axis < 3; axis++)
				for (size_t i = 1; i < curves[axis].size(); i++)
					if (!(curves[axis][i].Seconds > curves[axis][i - 1].Seconds))
						return Error{std::format("the keys of {} have to be in the order of their times, but [{}] at "
												 "{} s comes after one at {} s",
							"XYZ"[axis], i, curves[axis][i].Seconds, curves[axis][i - 1].Seconds)};
			return {};
		});
}

void Describe(StructBuilder<JointCurves>& type)
{
	type.Name("JointCurves");
	type.Field("Joint", &JointCurves::Joint, {.Note = "Its name in the skeleton", .IsRequired = true});
	type.Field("RestPosition", &JointCurves::RestPosition,
		{.Note = "How the joint stands without the animation. A curve without keys has this value, if another of the "
				 "same three has some",
			.Unit = "m"});
	type.Field("RestRotation", &JointCurves::RestRotation, {.Note = "What the angles of Rotation are counted from"});
	type.Field("RestScale", &JointCurves::RestScale);
	type.Field("Position", &JointCurves::Position,
		{.Note = "In metres from the joint above. Without any keys the joint stays where its skeleton has it"});
	type.Field("Rotation", &JointCurves::Rotation,
		{.Note = "In degrees around the joint's own axes from how it rests, first Z, then X, then Y"});
	type.Field("Scale", &JointCurves::Scale);
}

void Describe(StructBuilder<AnimationEvent>& type)
{
	type.Name("AnimationEvent");
	type.Field("Seconds", &AnimationEvent::Seconds, {.Unit = "s", .Min = 0, .IsRequired = true});
	type.Field("Name", &AnimationEvent::Name, {.Note = "What the game is told at that time", .IsRequired = true});
}

void Describe(StructBuilder<AnimationCurves>& type)
{
	type.Name("AnimationCurves");
	type.Field("Skeleton", &AnimationCurves::Skeleton,
		{.Note = "What it was made for. It moves any other skeleton whose joints have the same names",
			.AssetKind = Skeleton::s_AssetKind});
	type.Field("Seconds", &AnimationCurves::Seconds, {.Note = "How long it is", .Unit = "s", .Min = 0});
	type.Field("FramesPerSecond", &AnimationCurves::FramesPerSecond,
		{.Note = "Only for the editor, where keys snap to frames", .Min = 1, .Max = 1000});
	type.Field("IsLocked", &AnimationCurves::IsLocked,
		{.Note = "While it is, nothing else of the clip can be changed in the editor"});
	type.Field("Joints", &AnimationCurves::Joints);
	type.Field("Events", &AnimationCurves::Events);
	type.Check(
		[](const AnimationCurves& curves) -> Result<void>
		{
			std::set<std::string_view> names;
			for (const JointCurves& joint : curves.Joints)
				if (!names.insert(joint.Joint).second)
					return Error{std::format("the joint '{}' is there twice", joint.Joint)};
			for (const AnimationEvent& event : curves.Events)
				if (event.Seconds > curves.Seconds)
					return Error{std::format("the event '{}' at {} s comes after the end at {} s", event.Name,
						event.Seconds, curves.Seconds)};
			return {};
		});
}

JointCurves* AnimationCurves::Find(std::string_view joint)
{
	const auto found = std::ranges::find(Joints, joint, &JointCurves::Joint);
	return found == Joints.end() ? nullptr : &*found;
}

// ---------------------------------------------------------------------------------------------------------------------

namespace
{

bool IsByHand(HandleKind kind)
{
	return kind == HandleKind::Aligned || kind == HandleKind::Free;
}

// The last key at or before a time; -1: it is before the first.
int KeyBefore(const Curve& curve, float seconds)
{
	return static_cast<int>(std::ranges::upper_bound(curve, seconds, {}, &CurveKey::Seconds) - curve.begin()) - 1;
}

int KeyAt(const Curve& curve, float seconds)
{
	const int before = KeyBefore(curve, seconds + SameKeySeconds);
	return before >= 0 && seconds - curve[static_cast<size_t>(before)].Seconds < SameKeySeconds ? before : -1;
}

using Arc = std::array<glm::dvec2, 4>;

Arc ArcFrom(const Curve& curve, size_t key)
{
	const CurveKey &a = curve[key], &b = curve[key + 1];
	const vec2 from(a.Seconds, a.Value), to(b.Seconds, b.Value);
	vec2 out = HandlesOf(curve, key).Out, in = HandlesOf(curve, key + 1).In;
	// Together longer than the way itself they would make it turn back in time.
	const float length = out.x - in.x, span = to.x - from.x;
	if (length > span)
	{
		out *= span / length;
		in *= span / length;
	}
	return {glm::dvec2(from), glm::dvec2(from) + glm::dvec2(out), glm::dvec2(to) + glm::dvec2(in), glm::dvec2(to)};
}

double Along(const Arc& arc, int part, double share)
{
	const double rest = 1 - share;
	return rest * rest * rest * arc[0][part] + 3 * rest * rest * share * arc[1][part] +
		   3 * rest * share * share * arc[2][part] + share * share * share * arc[3][part];
}

// How far along the arc a time is. Newton's method, kept inside of what is known by halving it.
double ShareAt(const Arc& arc, double seconds)
{
	double low = 0, high = 1, share = (seconds - arc[0].x) / (arc[3].x - arc[0].x);
	for (int i = 0; i < 40 && high - low > 1e-9; i++)
	{
		const double off = Along(arc, 0, share) - seconds, rest = 1 - share;
		if (std::abs(off) < 1e-9)
			break;
		(off > 0 ? high : low) = share;
		const double slope = 3 * rest * rest * (arc[1].x - arc[0].x) + 6 * rest * share * (arc[2].x - arc[1].x) +
							 3 * share * share * (arc[3].x - arc[2].x);
		const double guess = slope > 1e-9 ? share - off / slope : -1;
		share = guess > low && guess < high ? guess : (low + high) / 2;
	}
	return share;
}

// On the way from a key to the next, both ends included, whatever comes after them. -1: before the first key.
float ValueFrom(const Curve& curve, int key, float seconds)
{
	if (key < 0)
		return curve.front().Value;
	const size_t from = static_cast<size_t>(key);
	const CurveKey& a = curve[from];
	if (from + 1 == curve.size() || a.Way == KeyWay::Constant)
		return a.Value;
	const CurveKey& b = curve[from + 1];
	if (seconds <= a.Seconds)
		return a.Value;
	if (seconds >= b.Seconds)
		return b.Value;
	if (a.Way != KeyWay::Curve)
		return glm::mix(a.Value, b.Value, Eased(a.Way, a.Ease, (seconds - a.Seconds) / (b.Seconds - a.Seconds)));
	const Arc arc = ArcFrom(curve, from);
	return static_cast<float>(Along(arc, 1, ShareAt(arc, seconds)));
}

// Whether all three turn together from their keys at the one time to those at the other.
bool IsTurn(const CurvesXyz& curves, const std::array<int, 3>& keys, float from, float to)
{
	for (int axis = 0; axis < 3; axis++)
	{
		const Curve& curve = curves[axis];
		const size_t key = static_cast<size_t>(keys[static_cast<size_t>(axis)]);
		if (keys[static_cast<size_t>(axis)] < 0 || key + 1 >= curve.size() || curve[key].Way != KeyWay::Turn ||
			std::abs(curve[key].Seconds - from) >= SameKeySeconds ||
			std::abs(curve[key + 1].Seconds - to) >= SameKeySeconds)
			return false;
	}
	return true;
}

std::array<int, 3> KeysBefore(const CurvesXyz& curves, float seconds)
{
	return {KeyBefore(curves.X, seconds), KeyBefore(curves.Y, seconds), KeyBefore(curves.Z, seconds)};
}

vec3 ValuesFrom(const CurvesXyz& curves, const std::array<int, 3>& keys, float seconds, vec3 otherwise)
{
	vec3 out = otherwise;
	for (int axis = 0; axis < 3; axis++)
		if (!curves[axis].empty())
			out[axis] = ValueFrom(curves[axis], keys[static_cast<size_t>(axis)], seconds);
	return out;
}

quat Turned(quat rest, vec3 degrees)
{
	return glm::normalize(rest * FromEulerDegrees(degrees));
}

// How long a straight piece of the way from a key to the next may be. What swings has to have some for each swing,
// however little time it takes.
template <class T>
float PieceOf(const Curve& curve, size_t key)
{
	const KeyWay way = curve[key].Way;
	if (way == KeyWay::Constant || (std::is_same_v<T, vec3> && way != KeyWay::Curve && !IsEased(way)))
		return 1e9f;
	const float whole = curve[key + 1].Seconds - curve[key].Seconds;
	return !IsEased(way) ? s_PieceSeconds : std::min(s_PieceSeconds, whole / (way >= KeyWay::Back ? 160.0f : 24.0f));
}

// `convert` makes the value of the channel out of the three numbers.
template <class T, class Convert>
AnimationChannel<T> BakePart(const CurvesXyz& curves, vec3 otherwise, Convert&& convert)
{
	AnimationChannel<T> out;
	if (curves.IsEmpty())
		return out;
	std::vector<float> times;
	for (int axis = 0; axis < 3; axis++)
		for (const CurveKey& key : curves[axis])
			times.push_back(key.Seconds);
	std::ranges::sort(times);
	const auto rest =
		std::ranges::unique(times, [](float a, float b) { return b - a < SameKeySeconds; }); // Keeps the first.
	times.erase(rest.begin(), rest.end());

	const auto add = [&](float seconds, const T& value)
	{
		if (!out.Times.empty() && out.Times.back() == seconds && out.Values.back() == value)
			return;
		out.Times.push_back(seconds);
		out.Values.push_back(value);
	};
	for (size_t i = 0; i + 1 < times.size(); i++)
	{
		const float from = times[i], to = times[i + 1];
		const std::array<int, 3> keys = KeysBefore(curves, (from + to) / 2);
		const auto value = [&](float seconds) { return convert(ValuesFrom(curves, keys, seconds, otherwise)); };
		float longest = 1e9f; // Of the pieces it takes here. All of it: one.
		for (int axis = 0; axis < 3; axis++)
			if (const int key = keys[static_cast<size_t>(axis)];
				key >= 0 && static_cast<size_t>(key) + 1 < curves[axis].size())
				longest = std::min(longest, PieceOf<T>(curves[axis], static_cast<size_t>(key)));
		if constexpr (std::is_same_v<T, quat>)
		{
			if (IsTurn(curves, keys, from, to))
				longest = 1e9f;
		}
		const int pieces = std::max(static_cast<int>(std::ceil((to - from) / longest)), 1);
		for (int piece = 0; piece < pieces; piece++)
		{
			const float seconds = glm::mix(from, to, static_cast<float>(piece) / static_cast<float>(pieces));
			add(seconds, value(seconds));
		}
		add(to, value(to));
	}
	add(times.back(),
		convert(ValuesFrom(curves, KeysBefore(curves, times.back() + SameKeySeconds), times.back(), otherwise)));
	out.Finish();
	return out;
}

} // namespace

KeyHandles HandlesOf(const Curve& curve, size_t key)
{
	const CurveKey& k = curve[key];
	const CurveKey* a = key > 0 ? &curve[key - 1] : nullptr;
	const CurveKey* b = key + 1 < curve.size() ? &curve[key + 1] : nullptr;
	const float after = b ? b->Seconds - k.Seconds : a ? k.Seconds - a->Seconds : 0.1f;
	const float before = a ? k.Seconds - a->Seconds : after;
	const float up = a ? k.Value - a->Value : 0, on = b ? b->Value - k.Value : 0;
	const float slope = a && b ? (up + on) / (before + after) : b ? on / after : a ? up / before : 0;
	float clamped = 0; // Level at the ends and where the curve turns round.
	if (a && b && up * on > 0)
	{
		const float most = 3 * std::min(std::abs(up / before), std::abs(on / after));
		clamped = std::clamp(slope, -most, most);
	}
	const auto lay = [&](HandleKind kind, float seconds, float whole, vec2 byHand)
	{
		switch (kind)
		{
		case HandleKind::AutoClamped:
			return vec2(seconds, clamped * seconds);
		case HandleKind::Auto:
			return vec2(seconds, slope * seconds);
		case HandleKind::Vector:
			return vec2(seconds, whole / 3);
		case HandleKind::Flat:
			return vec2(seconds, 0);
		default:
			return byHand;
		}
	};
	return {
		lay(k.In, -before / 3, -up, {k.InSeconds, k.InValue}), lay(k.Out, after / 3, on, {k.OutSeconds, k.OutValue})};
}

float ValueAt(const Curve& curve, float seconds, float otherwise)
{
	return curve.empty() ? otherwise : ValueFrom(curve, KeyBefore(curve, seconds), seconds);
}

vec3 ValuesAt(const CurvesXyz& curves, float seconds, vec3 otherwise)
{
	const std::array<int, 3> keys = KeysBefore(curves, seconds);
	const vec3 straight = ValuesFrom(curves, keys, seconds, otherwise);
	if (keys[0] < 0 || static_cast<size_t>(keys[0]) + 1 >= curves.X.size())
		return straight;
	const float from = curves.X[static_cast<size_t>(keys[0])].Seconds;
	const float to = curves.X[static_cast<size_t>(keys[0]) + 1].Seconds;
	if (!IsTurn(curves, keys, from, to))
		return straight;
	const auto at = [&](float time) { return FromEulerDegrees(ValuesFrom(curves, keys, time, otherwise)); };
	return ToEulerDegrees(MixRotations(at(from), at(to), (seconds - from) / (to - from)), straight);
}

Placement PlacementAt(const JointCurves& joint, float seconds)
{
	return {ValuesAt(joint.Position, seconds, joint.RestPosition),
		Turned(joint.RestRotation, ValuesAt(joint.Rotation, seconds, vec3(0))),
		ValuesAt(joint.Scale, seconds, joint.RestScale)};
}

CurveKey& SetKey(Curve& curve, float seconds, float value)
{
	if (const int there = KeyAt(curve, seconds); there >= 0)
	{
		curve[static_cast<size_t>(there)].Value = value;
		return curve[static_cast<size_t>(there)];
	}
	const size_t next = static_cast<size_t>(KeyBefore(curve, seconds) + 1);
	CurveKey key{.Seconds = seconds, .Value = value};
	if (!curve.empty())
	{
		key.Way = curve[next > 0 ? next - 1 : 0].Way;
		key.Ease = curve[next > 0 ? next - 1 : 0].Ease;
	}
	if (next > 0 && next < curve.size() && key.Way == KeyWay::Curve &&
		(IsByHand(curve[next - 1].Out) || IsByHand(curve[next].In)))
	{
		// Both halves of an arc are arcs again (de Casteljau).
		const Arc arc = ArcFrom(curve, next - 1);
		const double share = ShareAt(arc, seconds);
		const glm::dvec2 ab = glm::mix(arc[0], arc[1], share), bc = glm::mix(arc[1], arc[2], share),
						 cd = glm::mix(arc[2], arc[3], share);
		const glm::dvec2 left = glm::mix(ab, bc, share), right = glm::mix(bc, cd, share);
		const glm::dvec2 middle = glm::mix(left, right, share);
		const auto lay = [](float& outSeconds, float& outValue, glm::dvec2 handle)
		{
			outSeconds = static_cast<float>(handle.x);
			outValue = static_cast<float>(handle.y);
		};
		CurveKey &a = curve[next - 1], &b = curve[next];
		const auto keep = [](HandleKind& kind) { kind = IsByHand(kind) ? kind : HandleKind::Free; };
		keep(a.Out);
		keep(b.In);
		lay(a.OutSeconds, a.OutValue, ab - arc[0]);
		lay(b.InSeconds, b.InValue, cd - arc[3]);
		lay(key.InSeconds, key.InValue, left - middle);
		lay(key.OutSeconds, key.OutValue, right - middle);
		key.In = key.Out = HandleKind::Aligned;
	}
	return *curve.insert(curve.begin() + static_cast<std::ptrdiff_t>(next), key);
}

void SetKey(
	CurvesXyz& curves, int axis, float seconds, float value, std::optional<KeyWay> way, std::optional<KeyEase> ease)
{
	bool together = way == KeyWay::Turn;
	for (int one = 0; one < 3; one++)
		if (const Curve& curve = curves[one]; !curve.empty())
			together =
				together ||
				curve[static_cast<size_t>(std::max(KeyBefore(curve, seconds + SameKeySeconds), 0))].Way == KeyWay::Turn;
	const vec3 values = ValuesAt(curves, seconds, vec3(0));
	for (int one = 0; one < 3; one++)
		if (one == axis || together)
		{
			CurveKey& key = SetKey(curves[one], seconds, one == axis ? value : values[one]);
			key.Way = way.value_or(together ? KeyWay::Turn : key.Way);
			key.Ease = ease.value_or(key.Ease);
		}
}

size_t RemoveKeys(Curve& curve, float from, float to)
{
	return std::erase_if(curve,
		[&](const CurveKey& key) { return key.Seconds > from - SameKeySeconds && key.Seconds < to + SameKeySeconds; });
}

// ---------------------------------------------------------------------------------------------------------------------

Animation Bake(const AnimationCurves& curves)
{
	Animation out;
	out.Seconds = curves.Seconds;
	out.Skeleton = curves.Skeleton;
	out.Events = curves.Events;
	std::ranges::stable_sort(out.Events, {}, &AnimationEvent::Seconds);
	const auto same = [](vec3 values) { return values; };
	for (const JointCurves& joint : curves.Joints)
	{
		AnimationTrack& track = out.Tracks.emplace_back();
		track.Joint = joint.Joint;
		track.Rest = {joint.RestPosition, joint.RestRotation, joint.RestScale};
		track.Position = BakePart<vec3>(joint.Position, joint.RestPosition, same);
		track.Rotation =
			BakePart<quat>(joint.Rotation, vec3(0), [&](vec3 degrees) { return Turned(joint.RestRotation, degrees); });
		track.Scale = BakePart<vec3>(joint.Scale, joint.RestScale, same);
	}
	return out;
}

// `convert(value, last)` gives the three numbers for a value, near those of the key before.
template <class T, class Convert>
static CurvesXyz SplitPart(const AnimationChannel<T>& channel, Convert&& convert)
{
	CurvesXyz out;
	const size_t count = channel.Times.size();
	vec3 last(0);
	for (size_t i = 0; i < count; i++)
	{
		float seconds = channel.Times[i];
		if (!out.X.empty() && seconds - out.X.back().Seconds < SameKeySeconds)
			continue;
		KeyWay way = count == 1 || std::is_same_v<T, vec3> ? KeyWay::Linear : KeyWay::Turn;
		last = convert(channel.Values[i], last);
		const auto jumpsAfter = [&](size_t key)
		{ return key + 1 < count && channel.Times[key] == channel.Times[key + 1]; };
		if (i + 1 < count && jumpsAfter(i + 1) && channel.Values[i] == channel.Values[i + 1])
		{
			way = KeyWay::Constant;
			i++; // The second of the pair is the next one's turn.
		}
		else if (jumpsAfter(i)) // It moves up to a jump. A curve cannot have two values at one time.
			seconds -= 2 * SameKeySeconds;
		for (int axis = 0; axis < 3; axis++)
			out[axis].push_back({.Seconds = std::max(seconds, 0.0f), .Value = last[axis], .Way = way});
	}
	return out;
}

AnimationCurves ToCurves(const Animation& animation)
{
	AnimationCurves out;
	out.Skeleton = animation.Skeleton;
	out.Seconds = animation.Seconds;
	out.Events = animation.Events;
	const auto same = [](vec3 value, vec3) { return value; };
	for (const AnimationTrack& track : animation.Tracks)
	{
		const quat rest = glm::normalize(track.Rest.Rotation);
		out.Joints.push_back({.Joint = track.Joint,
			.RestPosition = track.Rest.Position,
			.RestRotation = rest,
			.RestScale = track.Rest.Scale,
			.Position = SplitPart(track.Position, same),
			.Rotation = SplitPart(track.Rotation,
				[&](quat value, vec3 last) { return ToEulerDegrees(glm::conjugate(rest) * value, last); }),
			.Scale = SplitPart(track.Scale, same)});
	}
	return out;
}

// ---------------------------------------------------------------------------------------------------------------------

namespace
{

class AnimationFile : public AssetFile
{
public:
	explicit AnimationFile(std::filesystem::path path)
		: m_Path(std::move(path))
	{
	}
	Result<std::shared_ptr<const void>> Read(const AssetPart*) override
	{
		AnimationCurves curves;
		if (const Result<void> good =
				LoadContentFile(m_Path, Animation::s_AssetKind, TypeOf<AnimationCurves>(), &curves);
			!good)
			return good.GetError();
		return std::shared_ptr<const void>(std::make_shared<Animation>(Bake(curves)));
	}

private:
	std::filesystem::path m_Path;
};

} // namespace

AssetImporter MakeAnimationImporter()
{
	return {.Kind = Animation::s_AssetKind,
		.Extensions = {".animation"},
		.Open = [](const AssetSource& source) -> Result<std::unique_ptr<AssetFile>>
		{ return std::unique_ptr<AssetFile>(std::make_unique<AnimationFile>(source.Path)); },
		.Content = &TypeOf<AnimationCurves>(),
		.ReadContent = [](const std::filesystem::path& path, void* content)
		{ return LoadContentFile(path, Animation::s_AssetKind, TypeOf<AnimationCurves>(), content); },
		.WriteContent = [](const std::filesystem::path& path, const void* content)
		{ return SaveContentFile(path, Animation::s_AssetKind, TypeOf<AnimationCurves>(), content); },
		.MakeContent = [](const void* loaded, void* content)
		{ *static_cast<AnimationCurves*>(content) = ToCurves(*static_cast<const Animation*>(loaded)); }};
}

} // namespace Engine
