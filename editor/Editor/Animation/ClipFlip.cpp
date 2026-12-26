#include "Editor/Animation/ClipFlip.h"

#include <algorithm>
#include <map>

namespace Engine::Editor
{

namespace
{

struct SideName
{
	std::string_view Own;
	std::string_view Other;
};
constexpr std::array<SideName, 10> s_SideNames = {{{"Left", "Right"}, {"Right", "Left"}, {"left", "right"},
	{"right", "left"}, {"LEFT", "RIGHT"}, {"RIGHT", "LEFT"}, {"L", "R"}, {"R", "L"}, {"l", "r"}, {"r", "l"}}};

bool IsSmall(char letter)
{
	return letter >= 'a' && letter <= 'z';
}

bool IsLarge(char letter)
{
	return letter >= 'A' && letter <= 'Z';
}

// Whether what is written there is a word, and not a part of another one like "Bright" or "Lung".
bool IsWord(std::string_view name, size_t from, size_t to)
{
	const auto at = [&](size_t i) { return i < name.size() ? name[i] : ' '; }; // Also for the one before the first.
	const char before = at(from - 1), after = at(to);
	if (to - from == 1)
	{
		constexpr std::string_view separators = "._- :";
		return separators.find(before) != std::string_view::npos && separators.find(after) != std::string_view::npos;
	}
	// A hump begins a word, also after or before an abbreviation: "UpperLeftArm", "IKLeftArm", "LEFTArm".
	const bool begins =
		(!IsSmall(before) && !IsLarge(before)) || (IsLarge(name[from]) && (IsSmall(before) || IsSmall(name[from + 1])));
	const bool ends =
		(!IsSmall(after) && !IsLarge(after)) || (IsLarge(after) && (IsSmall(name[to - 1]) || IsSmall(at(to + 1))));
	return begins && ends;
}

const ClipDoc::Joint& JointOf(const ClipDoc& doc, int joint)
{
	return doc.Joints()[static_cast<size_t>(joint)];
}

// How the axes of a joint lie in the figure at rest. -1: the figure's own.
mat3 AxesOf(const ClipDoc& doc, int joint)
{
	mat3 out(1.0f);
	for (; joint >= 0; joint = JointOf(doc, joint).Parent)
		out = glm::mat3_cast(glm::normalize(JointOf(doc, joint).Rest.Rotation)) * out;
	return out;
}

// What the angles of a joint are counted from: how it rests in the clip, which may be made for another figure.
mat3 StartOf(const ClipDoc& doc, int joint)
{
	const ClipDoc::Joint& own = JointOf(doc, joint);
	const std::vector<JointCurves>& all = doc.Curves().Joints;
	const auto found = std::ranges::find(all, own.Name, &JointCurves::Joint);
	return glm::mat3_cast(glm::normalize(found == all.end() ? own.Rest.Rotation : found->RestRotation));
}

// Takes what is seen in the axes `from` to its mirror image, seen in the axes `to`.
mat3 Mirror(const mat3& from, const mat3& to)
{
	return glm::transpose(to) * mat3(-1, 0, 0, 0, 1, 0, 0, 0, 1) * from;
}

mat3 Abs(const mat3& m)
{
	return {glm::abs(m[0]), glm::abs(m[1]), glm::abs(m[2])};
}

// Of axes at right angles that lie along the others, whichever along which and either way round: without the little
// that they are off. None: they lie across.
std::optional<mat3> Straightened(const mat3& axes)
{
	const mat3 straight(glm::round(axes[0]), glm::round(axes[1]), glm::round(axes[2]));
	const mat3 off = Abs(axes - straight);
	if (glm::any(glm::greaterThan(glm::max(off[0], glm::max(off[1], off[2])), vec3(1e-3f))))
		return {};
	return straight;
}

// Whole curves go to the axis that theirs lies along (Straightened), counted from `to` instead of `from`.
CurvesXyz Swapped(const CurvesXyz& curves, const mat3& axes, vec3 from, vec3 to)
{
	CurvesXyz out;
	for (int axis = 0; axis < 3; axis++)
		for (int other = 0; other < 3; other++)
			if (const float sign = axes[axis][other]; sign != 0)
			{
				out[other] = curves[axis];
				for (CurveKey& key : out[other])
				{
					key.Value = to[other] + sign * (key.Value - from[axis]);
					key.InValue *= sign;
					key.OutValue *= sign;
				}
			}
	return out;
}

// All three get keys wherever one of them has some. `convert` gives their values, and is asked for one time after the
// other.
template <class Convert>
CurvesXyz Anew(const CurvesXyz& curves, Convert&& convert)
{
	std::map<float, CurveKey> times;
	for (int axis = 0; axis < 3; axis++)
		for (const CurveKey& key : curves[axis])
			times.try_emplace(key.Seconds, key);
	CurvesXyz out;
	for (auto time = times.begin(); time != times.end(); ++time)
	{
		// Of times that are as good as one the last counts: only there all of their keys are reached.
		if (const auto next = std::next(time); next != times.end() && next->first - time->first < SameKeySeconds)
			continue;
		const vec3 values = convert(time->first);
		for (int axis = 0; axis < 3; axis++)
			out[axis].push_back(
				{.Seconds = time->first, .Value = values[axis], .Way = time->second.Way, .Ease = time->second.Ease});
	}
	return out;
}

// With W for how a joint is turned in the figure, G for the same at rest and M for the mirror, the other one has to be
// turned by W' = M W G^-1 M G', so that whatever hangs on it is mirrored. Seen from the joints above, that is
// L' = above L own^-1, and L is what the angles say, from where they are counted.
JointCurves FlippedJoint(const ClipDoc& doc, int joint, int other, const JointCurves& curves)
{
	const ClipDoc::Joint &from = JointOf(doc, joint), &to = JointOf(doc, other);
	const mat3 above = Mirror(AxesOf(doc, from.Parent), AxesOf(doc, to.Parent));
	const mat3 own = Mirror(AxesOf(doc, joint), AxesOf(doc, other));
	const mat3 start = glm::transpose(StartOf(doc, other)) * above * StartOf(doc, joint); // `own`, as a rule.
	const auto valuesAt = [&](JointPart part, float seconds)
	{ return ValuesAt(PartOf(curves, part), seconds, doc.ValuesOf(joint, part, seconds)); };
	JointCurves out;

	const vec3 rest = from.Rest.Position, otherRest = to.Rest.Position;
	if (const std::optional<mat3> straight = Straightened(above))
		out.Position = Swapped(curves.Position, *straight, rest, otherRest);
	else
		out.Position = Anew(curves.Position,
			[&](float seconds) { return otherRest + above * (valuesAt(JointPart::Position, seconds) - rest); });

	const std::optional<mat3> straight = Straightened(own);
	if (straight && Abs(*straight) == mat3(1.0f) && Straightened(start) == straight)
		// A mirror turns turning round, which the minus stands for.
		out.Rotation = Swapped(curves.Rotation, -*straight, vec3(0), vec3(0));
	else
	{
		const vec3 signs = -vec3(own[0][0], own[1][1], own[2][2]);
		vec3 before(0), degrees(0);
		out.Rotation = Anew(curves.Rotation,
			[&](float seconds)
			{
				const vec3 values = valuesAt(JointPart::Rotation, seconds);
				const mat3 turn = start * glm::mat3_cast(FromEulerDegrees(values)) * glm::transpose(own);
				// Near those of the key before, and as much further as signs alone would bring them: between arms that
				// are nearly alike more than half a circle from key to key stays that much.
				degrees = ToEulerDegrees(glm::quat_cast(turn), degrees + signs * (values - before));
				before = values;
				return degrees;
			});
	}

	// A stretch along axes that lie across is none along those of the other joint: there it stays as it is.
	out.Scale = straight ? Swapped(curves.Scale, Abs(*straight), vec3(0), vec3(0)) : curves.Scale;
	return out;
}

} // namespace

std::string NameOnOtherSide(std::string_view name)
{
	std::string out;
	for (size_t at = 0; at < name.size();)
	{
		const auto side = std::ranges::find_if(s_SideNames, [&](const SideName& one)
			{ return name.substr(at).starts_with(one.Own) && IsWord(name, at, at + one.Own.size()); });
		out += side == s_SideNames.end() ? name.substr(at, 1) : side->Other;
		at += side == s_SideNames.end() ? 1 : side->Own.size();
	}
	return out;
}

std::vector<CopiedKey> Flipped(const ClipDoc& doc, std::vector<CopiedKey> keys)
{
	std::ranges::stable_sort(keys, {}, [](const CopiedKey& copied) { return copied.Key.Seconds; });
	std::map<int, JointCurves> copied, flipped; // By the joint's number in the document.
	for (const CopiedKey& key : keys)
		if (const int joint = doc.Find(key.Joint); joint >= 0)
			PartOf(copied[joint], PartOf(key.Channel))[key.Channel % 3].push_back(key.Key);
	for (const auto& [joint, curves] : copied)
		if (const int other = doc.Find(NameOnOtherSide(JointOf(doc, joint).Name)); other >= 0)
			flipped[other] = FlippedJoint(doc, joint, other, curves);

	std::vector<CopiedKey> out;
	for (const auto& [joint, curves] : flipped)
		for (int channel = 0; channel < s_ChannelCount; channel++)
			for (const CurveKey& key : PartOf(curves, PartOf(channel))[channel % 3])
				out.push_back({JointOf(doc, joint).Name, channel, key});
	return out;
}

} // namespace Engine::Editor
