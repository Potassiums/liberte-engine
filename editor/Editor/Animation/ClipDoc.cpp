#include "Editor/Animation/ClipDoc.h"

#include "Engine/Animation/Skeleton.h"
#include "Engine/Reflect/Value.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>

namespace Engine::Editor
{

namespace
{

constexpr std::array s_PartNames = {"Position", "Rotation", "Scale"};
constexpr std::array<const char*, s_ChannelCount> s_ChannelNames = {"Position X", "Position Y", "Position Z",
	"Rotation X", "Rotation Y", "Rotation Z", "Scale X", "Scale Y", "Scale Z"};
constexpr std::array<const char*, s_ChannelCount> s_CurveNames = {"Position.X", "Position.Y", "Position.Z",
	"Rotation.X", "Rotation.Y", "Rotation.Z", "Scale.X", "Scale.Y", "Scale.Z"};

bool IsByHand(HandleKind kind)
{
	return kind == HandleKind::Aligned || kind == HandleKind::Free;
}

Curve& CurveOf(JointCurves& joint, int channel)
{
	return PartOf(joint, PartOf(channel))[channel % 3];
}

size_t IndexAt(const Curve& curve, float seconds) // Of the key at exactly that time; the count: there is none.
{
	const auto found = std::ranges::lower_bound(curve, seconds, {}, &CurveKey::Seconds);
	return found != curve.end() && found->Seconds == seconds ? size_t(found - curve.begin()) : curve.size();
}

void Lay(CurveKey& key, const KeyHandles& handles)
{
	key.InSeconds = handles.In.x;
	key.InValue = handles.In.y;
	key.OutSeconds = handles.Out.x;
	key.OutValue = handles.Out.y;
}

// Lays the other handle in one line with this one. It keeps its length as it is seen: by its time alone, one beside a
// handle that stands upright would reach up without end.
void Align(CurveKey& key, bool isOut, float steepness)
{
	const vec2 own =
		(isOut ? vec2(key.OutSeconds, key.OutValue) : vec2(key.InSeconds, key.InValue)) / vec2(1, steepness);
	float &seconds = isOut ? key.InSeconds : key.OutSeconds, &value = isOut ? key.InValue : key.OutValue;
	const float length = glm::length(own), other = glm::length(vec2(seconds, value / steepness));
	if (length <= 0)
		return;
	const float least = std::min(SameKeySeconds, std::abs(seconds));
	const vec2 to = -own / length * other;
	seconds = isOut ? std::min(to.x, -least) : std::max(to.x, least);
	value = to.y * steepness;
}

bool IsStraight(KeyWay way)
{
	return way == KeyWay::Linear || way == KeyWay::Turn;
}

// Seen from the other side: slow where it was fast.
KeyEase TurnedRound(KeyWay way, KeyEase ease)
{
	if (!IsEased(way) || ease == KeyEase::InOut)
		return ease;
	return EaseOf(way, ease) == KeyEase::In ? KeyEase::Out : KeyEase::In;
}

// About as much of a value as looks as long as a second where all of the curve is seen.
float SteepnessOf(const Curve& curve)
{
	if (curve.size() < 2)
		return 1;
	const auto [low, high] = std::ranges::minmax(curve, {}, &CurveKey::Value);
	return std::max((high.Value - low.Value) / (curve.back().Seconds - curve.front().Seconds) * 3, 1e-4f);
}

// From the difference and not from the cosine, which has no digits left for small angles.
float DegreesBetween(quat a, quat b)
{
	const float minus = glm::length(a - b), plus = glm::length(a + b);
	return glm::degrees(4 * std::asin(std::min(1.0f, std::min(minus, plus) / 2)));
}

} // namespace

const char* NameOf(JointPart part)
{
	return s_PartNames[static_cast<size_t>(part)];
}

const char* NameOfChannel(int channel)
{
	return s_ChannelNames[static_cast<size_t>(channel)];
}

const char* CurveOfChannel(int channel)
{
	return s_CurveNames[static_cast<size_t>(channel)];
}

std::optional<int> ChannelOfCurve(std::string_view curve)
{
	const auto found = std::ranges::find(s_CurveNames, curve);
	return found == s_CurveNames.end() ? std::optional<int>() : static_cast<int>(found - s_CurveNames.begin());
}

CurvesXyz& PartOf(JointCurves& joint, JointPart part)
{
	return part == JointPart::Position ? joint.Position : part == JointPart::Rotation ? joint.Rotation : joint.Scale;
}

const CurvesXyz& PartOf(const JointCurves& joint, JointPart part)
{
	return part == JointPart::Position ? joint.Position : part == JointPart::Rotation ? joint.Rotation : joint.Scale;
}

std::optional<SeenHandle> HandleOf(const Curve& curve, size_t key, bool isOut)
{
	if (isOut ? key + 1 >= curve.size() : key == 0)
		return {};
	const KeyWay way = curve[isOut ? key : key - 1].Way;
	if (way == KeyWay::Curve)
		return SeenHandle{isOut ? HandlesOf(curve, key).Out : HandlesOf(curve, key).In};
	if (!IsStraight(way))
		return {};
	const CurveKey &own = curve[key], &other = curve[isOut ? key + 1 : key - 1];
	return SeenHandle{vec2(other.Seconds - own.Seconds, other.Value - own.Value) / 3.0f, true};
}

void KeySet::Add(const KeyRef& key)
{
	const auto at = std::ranges::lower_bound(m_Keys, key);
	if (at == m_Keys.end() || *at != key)
		m_Keys.insert(at, key);
}

void KeySet::Remove(const KeyRef& key)
{
	const auto at = std::ranges::lower_bound(m_Keys, key);
	if (at != m_Keys.end() && *at == key)
		m_Keys.erase(at);
}

// ---------------------------------------------------------------------------------------------------------------------

ClipDoc::ClipDoc(AnimationCurves curves, const Skeleton* skeleton)
	: m_Curves(std::move(curves))
{
	if (skeleton)
		for (const SkeletonJoint& joint : skeleton->Joints)
			m_Joints.push_back({joint.Name, joint.Parent, joint.Rest});
	for (const JointCurves& joint : m_Curves.Joints)
		if (!skeleton || skeleton->Find(joint.Joint) < 0)
			m_Joints.push_back({joint.Joint, -1, {joint.RestPosition, joint.RestRotation, joint.RestScale}});
	Reindex();
}

void ClipDoc::Reindex()
{
	std::map<std::string_view, int> indices;
	for (size_t i = 0; i < m_Curves.Joints.size(); i++)
		indices[m_Curves.Joints[i].Joint] = static_cast<int>(i);
	m_Indices.assign(m_Joints.size(), -1);
	for (size_t i = 0; i < m_Joints.size(); i++)
		if (const auto found = indices.find(m_Joints[i].Name); found != indices.end())
			m_Indices[i] = found->second;
}

int ClipDoc::Find(std::string_view joint) const
{
	const auto found = std::ranges::find(m_Joints, joint, &Joint::Name);
	return found == m_Joints.end() ? -1 : static_cast<int>(found - m_Joints.begin());
}

const Curve& ClipDoc::CurveOf(ChannelRef channel) const
{
	static const Curve none;
	const int index = m_Indices[static_cast<size_t>(channel.Joint)];
	return index < 0
			   ? none
			   : PartOf(m_Curves.Joints[static_cast<size_t>(index)], PartOf(channel.Channel))[channel.Channel % 3];
}

const CurveKey* ClipDoc::KeyOf(const KeyRef& key) const
{
	if (key.Joint < 0 || static_cast<size_t>(key.Joint) >= m_Joints.size())
		return nullptr;
	const Curve& curve = CurveOf(key.On());
	const size_t at = IndexAt(curve, key.Seconds);
	return at < curve.size() ? &curve[at] : nullptr;
}

const CurveKey* ClipDoc::KeyAt(ChannelRef channel, float seconds) const
{
	const Curve& curve = CurveOf(channel);
	const auto found = std::ranges::lower_bound(curve, seconds - SameKeySeconds, {}, &CurveKey::Seconds);
	return found != curve.end() && found->Seconds < seconds + SameKeySeconds ? &*found : nullptr;
}

bool ClipDoc::HasKeys(int joint, JointPart part) const
{
	const int index = m_Indices[static_cast<size_t>(joint)];
	return index >= 0 && !PartOf(m_Curves.Joints[static_cast<size_t>(index)], part).IsEmpty();
}

bool ClipDoc::HasKeys(int joint) const
{
	return std::ranges::any_of(s_JointParts, [&](JointPart part) { return HasKeys(joint, part); });
}

vec3 ClipDoc::ValuesOf(int joint, JointPart part, float seconds) const
{
	const int index = m_Indices[static_cast<size_t>(joint)];
	const JointCurves* curves = index < 0 ? nullptr : &m_Curves.Joints[static_cast<size_t>(index)];
	const Placement& rest = m_Joints[static_cast<size_t>(joint)].Rest;
	if (curves && !PartOf(*curves, part).IsEmpty())
		return ValuesAt(PartOf(*curves, part), seconds,
			part == JointPart::Position   ? curves->RestPosition
			: part == JointPart::Rotation ? vec3(0)
										  : curves->RestScale);
	if (part != JointPart::Rotation)
		return part == JointPart::Position ? rest.Position : rest.Scale;
	return curves ? ToEulerDegrees(glm::conjugate(glm::normalize(curves->RestRotation)) * rest.Rotation, vec3(0))
				  : vec3(0);
}

Placement ClipDoc::PlaceOf(
	int joint, const Placement& rest, float seconds, const std::array<std::optional<vec3>, 3>& values) const
{
	Placement out = rest;
	const int index = m_Indices[static_cast<size_t>(joint)];
	const auto numbers = [&](JointPart part) -> std::optional<vec3>
	{
		if (const std::optional<vec3>& given = values[static_cast<size_t>(part)])
			return given;
		return HasKeys(joint, part) ? ValuesOf(joint, part, seconds) : std::optional<vec3>();
	};
	if (const std::optional<vec3> position = numbers(JointPart::Position))
		out.Position = *position;
	if (const std::optional<vec3> scale = numbers(JointPart::Scale))
		out.Scale = *scale;
	if (const std::optional<vec3> degrees = numbers(JointPart::Rotation))
		out.Rotation = glm::normalize((index < 0 ? m_Joints[static_cast<size_t>(joint)].Rest.Rotation
												 : m_Curves.Joints[static_cast<size_t>(index)].RestRotation) *
									  FromEulerDegrees(*degrees));
	return out;
}

// --- changing it ---

JointCurves& ClipDoc::Own(int joint)
{
	int& index = m_Indices[static_cast<size_t>(joint)];
	if (index < 0)
	{
		index = static_cast<int>(m_Curves.Joints.size());
		const Joint& own = m_Joints[static_cast<size_t>(joint)];
		m_Curves.Joints.push_back({.Joint = own.Name,
			.RestPosition = own.Rest.Position,
			.RestRotation = own.Rest.Rotation,
			.RestScale = own.Rest.Scale});
	}
	return m_Curves.Joints[static_cast<size_t>(index)];
}

void ClipDoc::SetKey(int joint, JointPart part, float seconds, vec3 values)
{
	CurvesXyz& curves = PartOf(Own(joint), part);
	for (int axis = 0; axis < 3; axis++)
	{
		const bool isFirst = curves[axis].empty();
		CurveKey& key = Engine::SetKey(curves[axis], seconds, values[axis]);
		if (isFirst)
			key.Way = KeyWay::Curve;
	}
}

// Has `change` turn the chosen keys of each curve into what they are to be, and puts them among the others.
template <class Change>
KeySet ClipDoc::Rebuild(const KeySet& keys, bool copies, Change&& change)
{
	KeySet now;
	const std::span<const KeyRef> all = keys.All();
	for (size_t begin = 0, end = 0; begin < all.size(); begin = end)
	{
		const ChannelRef channel = all[begin].On();
		while (end < all.size() && all[end].On() == channel)
			end++;
		if (!KeyOf(all[begin]) && CurveOf(channel).empty())
			continue;
		Curve& curve = Editor::CurveOf(Own(channel.Joint), channel.Channel);
		Curve moved;
		for (const KeyRef& key : all.subspan(begin, end - begin))
			if (const size_t at = IndexAt(curve, key.Seconds); at < curve.size())
			{
				moved.push_back(curve[at]);
				if (!copies)
					curve.erase(curve.begin() + static_cast<std::ptrdiff_t>(at));
			}
		for (CurveKey& key : moved)
			change(KeyRef{channel.Joint, channel.Channel, key.Seconds}, key);
		std::ranges::stable_sort(moved, {}, &CurveKey::Seconds);
		// Of several at one time the first stays.
		const auto rest = std::ranges::unique(
			moved, [](const CurveKey& a, const CurveKey& b) { return b.Seconds - a.Seconds < SameKeySeconds; });
		moved.erase(rest.begin(), rest.end());
		std::erase_if(curve,
			[&](const CurveKey& key)
			{
				const auto near = std::ranges::lower_bound(
					moved, key.Seconds - SameKeySeconds, std::less_equal<>(), &CurveKey::Seconds);
				return near != moved.end() && near->Seconds < key.Seconds + SameKeySeconds;
			});
		for (const CurveKey& key : moved)
			now.Add({channel.Joint, channel.Channel, key.Seconds});
		curve.insert(curve.end(), moved.begin(), moved.end());
		std::ranges::sort(curve, {}, &CurveKey::Seconds);
	}
	return now;
}

void ClipDoc::Remove(const KeySet& keys)
{
	for (const KeyRef& key : keys.All())
		if (KeyOf(key))
		{
			Curve& curve = Editor::CurveOf(Own(key.Joint), key.Channel);
			curve.erase(curve.begin() + static_cast<std::ptrdiff_t>(IndexAt(curve, key.Seconds)));
		}
}

KeySet ClipDoc::Move(const KeySet& keys, const std::function<void(const KeyRef&, float&, float&)>& to, bool copies)
{
	return Rebuild(keys, copies,
		[&](const KeyRef& ref, CurveKey& key)
		{
			to(ref, key.Seconds, key.Value);
			// One after the end, which a shorter clip has kept, stays there and is not pushed onto the last one.
			key.Seconds = std::clamp(key.Seconds, 0.0f, std::max(m_Curves.Seconds, ref.Seconds));
		});
}

KeySet ClipDoc::Scale(const KeySet& keys, float seconds, float bySeconds, float value, float byValues,
	const std::function<float(float)>& snap)
{
	float end = m_Curves.Seconds; // Or where the last of them is, if the clip was made shorter.
	for (const KeyRef& key : keys.All())
		end = std::max(end, key.Seconds);
	for (const KeyRef& key : keys.All()) // Not so far that one of them would leave the clip.
	{
		const float from = key.Seconds - seconds;
		const float most = bySeconds * from > 0 ? end - seconds : seconds;
		if (std::abs(bySeconds * from) > std::max(most, 0.0f) && from != 0)
			bySeconds = std::copysign(std::max(most, 0.0f) / std::abs(from), bySeconds);
	}
	std::map<KeyRef, std::pair<KeyWay, KeyEase>> ways;
	if (bySeconds < 0) // Turned round, the way that led to a key is the one that goes on from it.
	{
		std::vector<KeyRef> run; // Of one curve.
		const auto turn = [&]
		{
			for (size_t i = 0; i < run.size(); i++)
			{
				const CurveKey& from = *KeyOf(run[i > 0 ? i - 1 : run.size() - 1]);
				ways[run[i]] = {from.Way, i > 0 ? TurnedRound(from.Way, from.Ease) : from.Ease};
			}
			run.clear();
		};
		for (const KeyRef& key : keys.All())
		{
			if (!run.empty() && run.front().On() != key.On())
				turn();
			if (KeyOf(key))
				run.push_back(key);
		}
		turn();
	}
	return Rebuild(keys, false,
		[&](const KeyRef& ref, CurveKey& key)
		{
			if (const auto way = ways.find(ref); way != ways.end())
				std::tie(key.Way, key.Ease) = way->second;
			if (bySeconds != 1)
				key.Seconds = seconds + (key.Seconds - seconds) * bySeconds;
			if (snap)
				key.Seconds = snap(key.Seconds);
			key.Seconds = std::clamp(key.Seconds, 0.0f, end);
			if (byValues != 1)
				key.Value = value + (key.Value - value) * byValues;
			vec2 in(key.InSeconds * bySeconds, key.InValue * byValues),
				out(key.OutSeconds * bySeconds, key.OutValue * byValues);
			if (bySeconds < 0)
			{
				std::swap(in, out);
				std::swap(key.In, key.Out);
			}
			Lay(key, {in, out});
		});
}

std::optional<KeySet> ClipDoc::Mirror(const KeySet& keys, std::optional<float> seconds, std::optional<float> value)
{
	if (seconds)
		for (const KeyRef& key : keys.All())
			if (const float to = 2 * *seconds - key.Seconds;
				to < -SameKeySeconds || to > m_Curves.Seconds + SameKeySeconds)
				return {};
	return Scale(keys, seconds.value_or(0), seconds ? -1.0f : 1.0f, value.value_or(0), value ? -1.0f : 1.0f);
}

void ClipDoc::MoveHandle(const KeyRef& ref, bool isOut, vec2 to, float steepness)
{
	if (!KeyOf(ref))
		return;
	Curve& curve = Editor::CurveOf(Own(ref.Joint), ref.Channel);
	const size_t at = IndexAt(curve, ref.Seconds);
	if (const std::optional<SeenHandle> seen = HandleOf(curve, at, isOut); seen && seen->IsStraight)
	{
		const size_t from = isOut ? at : at - 1;
		curve[from].Way = KeyWay::Curve;
		curve[from].Out = curve[from + 1].In = HandleKind::Vector; // The other end keeps it as straight as it was.
	}
	CurveKey& key = curve[at];
	HandleKind &own = isOut ? key.Out : key.In, &other = isOut ? key.In : key.Out;
	const KeyHandles now = HandlesOf(curve, at);
	if (own == HandleKind::Vector)
		own = HandleKind::Free;
	else if (!IsByHand(own))
		own = HandleKind::Aligned;
	if (own == HandleKind::Aligned && other != HandleKind::Free)
		other = HandleKind::Aligned;
	Lay(key, {isOut ? now.In : vec2(std::min(to.x, 0.0f), to.y), isOut ? vec2(std::max(to.x, 0.0f), to.y) : now.Out});
	if (own == HandleKind::Aligned && other == HandleKind::Aligned)
		Align(key, isOut, steepness);
}

void ClipDoc::SetWay(const KeySet& keys, KeyWay way)
{
	for (const KeyRef& ref : keys.All())
		if (KeyOf(ref))
		{
			Curve& curve = Editor::CurveOf(Own(ref.Joint), ref.Channel);
			const bool isTurn = way == KeyWay::Turn && PartOf(ref.Channel) != JointPart::Rotation;
			curve[IndexAt(curve, ref.Seconds)].Way = isTurn ? KeyWay::Linear : way;
		}
}

void ClipDoc::SetEase(const KeySet& keys, KeyEase ease)
{
	for (const KeyRef& ref : keys.All())
		if (KeyOf(ref))
		{
			Curve& curve = Editor::CurveOf(Own(ref.Joint), ref.Channel);
			curve[IndexAt(curve, ref.Seconds)].Ease = ease;
		}
}

void ClipDoc::SetHandles(const KeySet& keys, HandleKind kind)
{
	std::set<ChannelRef> channels;
	for (const KeyRef& ref : keys.All())
		if (KeyOf(ref))
			channels.insert(ref.On());
	for (const ChannelRef& channel : channels)
	{
		Curve& curve = Editor::CurveOf(Own(channel.Joint), channel.Channel);
		const auto isChosen = [&](size_t key)
		{ return keys.Has({channel.Joint, channel.Channel, curve[key].Seconds}); };
		// The way from this key becomes a curve. Its other end keeps it as straight as it was.
		const auto bend = [&](size_t from)
		{
			if (curve[from].Way == KeyWay::Curve || curve[from].Way == KeyWay::Constant)
				return;
			curve[from].Way = KeyWay::Curve;
			if (!isChosen(from))
				curve[from].Out = HandleKind::Vector;
			if (from + 1 < curve.size() && !isChosen(from + 1))
				curve[from + 1].In = HandleKind::Vector;
		};
		for (size_t i = 0; i < curve.size(); i++)
		{
			if (!isChosen(i))
				continue;
			if (curve[i].Way == KeyWay::Constant)
				curve[i].Way = KeyWay::Linear; // Its handle is to count.
			bend(i);
			if (i > 0 && !IsEased(curve[i - 1].Way)) // Such a way has no handles, and is that of another key.
				bend(i - 1);
		}
		const float steepness = SteepnessOf(curve);
		const Curve before = curve; // What is laid by hand begins where it lay beside the others as they were.
		for (size_t i = 0; i < curve.size(); i++)
			if (isChosen(i))
			{
				if (IsByHand(kind))
					Lay(curve[i], HandlesOf(before, i));
				curve[i].In = curve[i].Out = kind;
				if (kind == HandleKind::Aligned)
					Align(curve[i], true, steepness);
			}
	}
}

KeyWay ClipDoc::WayOf(const KeyRef& ref) const
{
	const CurveKey* key = KeyOf(ref);
	if (!key || key->Way != KeyWay::Turn)
		return key ? key->Way : KeyWay::Linear;
	const auto next = [&](int channel) -> const CurveKey*
	{
		const Curve& curve = CurveOf({ref.Joint, channel});
		const CurveKey* own = KeyAt({ref.Joint, channel}, ref.Seconds);
		return own && own != &curve.back() ? own + 1 : nullptr;
	};
	const CurveKey* after = next(ref.Channel);
	if (!after) // The last one goes nowhere.
		return KeyWay::Turn;
	const int first = ref.Channel / 3 * 3;
	for (int channel = first; channel < first + 3; channel++)
	{
		const CurveKey* own = KeyAt({ref.Joint, channel}, ref.Seconds);
		const CurveKey* other = next(channel);
		if (!own || own->Way != KeyWay::Turn || !other || std::abs(other->Seconds - after->Seconds) >= SameKeySeconds)
			return KeyWay::Linear;
	}
	return KeyWay::Turn;
}

std::vector<CopiedKey> ClipDoc::Copy(const KeySet& keys) const
{
	std::vector<CopiedKey> out;
	for (const KeyRef& ref : keys.All())
		if (const CurveKey* key = KeyOf(ref))
			out.push_back({m_Joints[static_cast<size_t>(ref.Joint)].Name, ref.Channel, *key});
	return out;
}

KeySet ClipDoc::Paste(std::span<const CopiedKey> keys, float seconds)
{
	KeySet now;
	if (keys.empty())
		return now;
	const float first =
		std::ranges::min(keys, {}, [](const CopiedKey& copied) { return copied.Key.Seconds; }).Key.Seconds;
	for (const CopiedKey& copied : keys)
	{
		const int joint = Find(copied.Joint);
		const float at = copied.Key.Seconds - first + seconds;
		if (joint < 0 || at > m_Curves.Seconds + SameKeySeconds)
			continue;
		CurveKey& key = Engine::SetKey(Editor::CurveOf(Own(joint), copied.Channel), at, copied.Key.Value);
		const float there = key.Seconds;
		key = copied.Key;
		key.Seconds = there;
		now.Add({joint, copied.Channel, there});
	}
	return now;
}

// ---------------------------------------------------------------------------------------------------------------------

namespace
{

// The three curves of a part, looked at in steps of half a frame, from which a few keys are chosen that say the same.
class Thinner
{
public:
	using Off = std::function<float(size_t at, vec3 values)>; // By how much values are off there.

	struct Kept
	{
		size_t At = 0;
		std::array<KeyWay, 3> Way{};
		vec3 In{0.0f}, Out{0.0f}; // How steep it is on both sides.
		bool IsCorner = false;
	};

	std::vector<float> Times;
	std::vector<vec3> Values;
	std::vector<quat> Turns; // Of a rotation, the same.
	std::vector<Kept> Keys;
	float Worst = 0;

	Thinner(const CurvesXyz& curves, float from, float to, float step)
		: m_Step(step)
	{
		// Where a value jumps at the end of a hold there has to be a key before the jump and one at it. What lies
		// between two such times goes on evenly, or is held.
		std::vector<float> cuts{from, to};
		for (int axis = 0; axis < 3; axis++)
			for (size_t i = 0; i + 1 < curves[axis].size(); i++)
				if (const CurveKey &key = curves[axis][i], &next = curves[axis][i + 1];
					key.Way == KeyWay::Constant && std::abs(key.Value - next.Value) > 1e-5f)
				{
					cuts.push_back(key.Seconds);
					cuts.push_back(next.Seconds);
				}
		std::ranges::sort(cuts);
		const auto rest = std::ranges::unique(cuts, [](float a, float b) { return b - a < SameKeySeconds; });
		cuts.erase(rest.begin(), rest.end());
		cuts.back() = to;

		Times = {from};
		for (size_t i = 1; i < cuts.size(); i++)
		{
			Stretch stretch{.From = Times.size() - 1};
			const float little = step * 0.04f;
			for (float at = (std::floor(cuts[i - 1] / step + 0.04f) + 1) * step; at < cuts[i] - little; at += step)
				Times.push_back(at);
			Times.push_back(cuts[i]);
			stretch.To = Times.size() - 1;
			for (int axis = 0; axis < 3; axis++)
			{
				const Curve& curve = curves[axis];
				const auto next = std::ranges::upper_bound(curve, cuts[i - 1] + SameKeySeconds, {}, &CurveKey::Seconds);
				stretch.IsHeld[static_cast<size_t>(axis)] = next != curve.begin() && next != curve.end() &&
															std::prev(next)->Way == KeyWay::Constant &&
															next->Seconds > cuts[i] - SameKeySeconds;
			}
			m_Stretches.push_back(stretch);
		}
	}

	void Run(float most, const Off& off)
	{
		std::vector<vec3> endings; // How steep each stretch but the last ends: the In of the first key of the next.
		for (const Stretch& stretch : m_Stretches)
		{
			Fit(stretch, most, off);
			vec3 ending(0);
			for (int axis = 0; axis < 3; axis++)
				ending[axis] = Slope(stretch, stretch.To, axis);
			if (stretch.To + 1 == Times.size())
				Keys.push_back({stretch.To, {KeyWay::Curve, KeyWay::Curve, KeyWay::Curve}, ending, ending, false});
			else
				endings.push_back(ending);
		}
		size_t next = 0;
		for (Kept& key : Keys)
			if (key.IsCorner)
				key.In = endings[next++];
	}

private:
	struct Stretch
	{
		size_t From = 0, To = 0;
		std::array<bool, 3> IsHeld{};
	};

	// Over the frame beside it on both sides, but not over a jump.
	float Slope(const Stretch& stretch, size_t at, int axis) const
	{
		if (stretch.IsHeld[static_cast<size_t>(axis)])
			return 0;
		const size_t a = std::max(at, stretch.From + 2) - 2, b = std::min(at + 2, stretch.To);
		return (Values[b][axis] - Values[a][axis]) / (Times[b] - Times[a]);
	}
	bool IsWhole(size_t at) const
	{
		const float frame = Times[at] / (2 * m_Step);
		return std::abs(frame - std::round(frame)) < 0.02f;
	}
	void Keep(const Stretch& stretch, size_t at, KeyWay way)
	{
		Kept key{at, {way, way, way}, {}, {}, at == stretch.From && at > 0};
		for (int axis = 0; axis < 3; axis++)
		{
			if (stretch.IsHeld[static_cast<size_t>(axis)])
				key.Way[static_cast<size_t>(axis)] = KeyWay::Constant;
			key.In[axis] = key.Out[axis] = Slope(stretch, at, axis);
		}
		Keys.push_back(key);
	}
	void Fit(const Stretch& stretch, float most, const Off& off)
	{
		const bool holds = std::ranges::any_of(stretch.IsHeld, std::identity());
		std::vector<std::pair<size_t, size_t>> open{{stretch.From, stretch.To}};
		while (!open.empty())
		{
			const auto [a, b] = open.back();
			open.pop_back();
			const float wide = Times[b] - Times[a];
			float farthest = 0;
			size_t where = 0;
			for (size_t i = a + 1; i < b; i++)
			{
				// The handles are a third of the way long, so that the time is the share along the curve.
				const float share = (Times[i] - Times[a]) / wide, rest = 1 - share;
				vec3 values;
				for (int axis = 0; axis < 3; axis++)
				{
					const float from = Values[a][axis], to = Values[b][axis],
								one = from + Slope(stretch, a, axis) * wide / 3,
								two = to - Slope(stretch, b, axis) * wide / 3;
					values[axis] = stretch.IsHeld[static_cast<size_t>(axis)]
									   ? from
									   : rest * rest * rest * from + 3 * rest * rest * share * one +
											 3 * rest * share * share * two + share * share * share * to;
				}
				if (const float by = off(i, values); by > farthest)
				{
					farthest = by;
					where = i;
				}
			}
			if (farthest <= most)
			{
				Keep(stretch, a, KeyWay::Curve);
				Worst = std::max(Worst, farthest);
				continue;
			}
			std::optional<size_t> middle; // The whole frame that is nearest to where it is off the most.
			for (size_t i = a + 1; i < b; i++)
				if (IsWhole(i) &&
					(!middle || std::abs(Times[i] - Times[where]) < std::abs(Times[*middle] - Times[where])))
					middle = i;
			if (middle)
			{
				open.push_back({*middle, b});
				open.push_back({a, *middle});
				continue;
			}
			// There is none between them. It goes on in the plainest way, and how far off that is counts.
			const bool isTurn = !Turns.empty() && !holds;
			Keep(stretch, a, isTurn ? KeyWay::Turn : KeyWay::Linear);
			for (size_t i = a + 1; i < b; i++)
			{
				const float share = (Times[i] - Times[a]) / wide;
				if (isTurn)
				{
					Worst = std::max(Worst, DegreesBetween(MixRotations(Turns[a], Turns[b], share), Turns[i]));
					continue;
				}
				vec3 values = glm::mix(Values[a], Values[b], share);
				for (int axis = 0; axis < 3; axis++)
					if (stretch.IsHeld[static_cast<size_t>(axis)])
						values[axis] = Values[a][axis];
				Worst = std::max(Worst, off(i, values));
			}
		}
	}

	float m_Step;
	std::vector<Stretch> m_Stretches;
};

} // namespace

ClipDoc::Thinned ClipDoc::Thin(std::span<const int> joints, float degrees, float metres)
{
	Thinned out;
	const float step = 0.5f / m_Curves.FramesPerSecond;
	for (const int joint : joints)
		for (const JointPart part : s_JointParts)
		{
			if (!HasKeys(joint, part))
				continue;
			CurvesXyz& curves = PartOf(Own(joint), part);
			size_t count = 0;
			float from = std::numeric_limits<float>::max(), to = 0;
			for (int axis = 0; axis < 3; axis++)
				if (const Curve& curve = curves[axis]; !curve.empty())
				{
					count += curve.size();
					from = std::min(from, curve.front().Seconds);
					to = std::max(to, curve.back().Seconds);
				}
			out.Before += count;
			out.After += count;
			if (count <= 3 || to - from < 3 * step)
				continue;

			const bool isRotation = part == JointPart::Rotation;
			Thinner thinner(curves, from, to, step);
			for (const float seconds : thinner.Times)
			{
				vec3 values = ValuesOf(joint, part, seconds);
				if (isRotation)
				{
					const quat turn = FromEulerDegrees(values);
					if (!thinner.Values.empty())
						values = ToEulerDegrees(turn, thinner.Values.back());
					thinner.Turns.push_back(turn);
				}
				thinner.Values.push_back(values);
			}
			thinner.Run(isRotation ? degrees : metres,
				[&](size_t at, vec3 values)
				{
					return isRotation ? DegreesBetween(FromEulerDegrees(values), thinner.Turns[at])
									  : glm::length(values - thinner.Values[at]);
				});
			const std::vector<Thinner::Kept>& kept = thinner.Keys;
			if (kept.size() * 3 >= count)
				continue;
			for (int axis = 0; axis < 3; axis++)
			{
				curves[axis].clear();
				for (size_t i = 0; i < kept.size(); i++)
				{
					const float at = thinner.Times[kept[i].At];
					const float before = i > 0 ? (at - thinner.Times[kept[i - 1].At]) / 3 : step;
					const float after = i + 1 < kept.size() ? (thinner.Times[kept[i + 1].At] - at) / 3 : step;
					const bool isBroken = kept[i].IsCorner && kept[i].In[axis] != kept[i].Out[axis];
					const HandleKind kind = isBroken ? HandleKind::Free : HandleKind::Aligned;
					curves[axis].push_back({.Seconds = at,
						.Value = thinner.Values[kept[i].At][axis],
						.Way = kept[i].Way[static_cast<size_t>(axis)],
						.In = kind,
						.Out = kind,
						.InSeconds = -before,
						.InValue = -kept[i].In[axis] * before,
						.OutSeconds = after,
						.OutValue = kept[i].Out[axis] * after});
				}
			}
			out.After -= count - kept.size() * 3;
			float& worst = isRotation ? out.Degrees : out.Metres;
			worst = std::max(worst, thinner.Worst);
		}
	return out;
}

// ---------------------------------------------------------------------------------------------------------------------

Json CurvesBetween(const ClipDoc& before, const ClipDoc& after)
{
	Json out = Json::MakeArray();
	for (size_t joint = 0; joint < after.Joints().size(); joint++)
		for (int channel = 0; channel < s_ChannelCount; channel++)
		{
			const ChannelRef ref{static_cast<int>(joint), channel};
			const Curve& now = after.CurveOf(ref);
			if (now == before.CurveOf(ref))
				continue;
			Json keys = Json::MakeArray();
			for (const CurveKey& key : now)
				keys.Append(ToJson(key));
			out.Append(Json::MakeObject({{"Joint", after.Joints()[joint].Name}, {"Curve", CurveOfChannel(channel)},
				{"Keys", std::move(keys)}}));
		}
	return out;
}

} // namespace Engine::Editor
