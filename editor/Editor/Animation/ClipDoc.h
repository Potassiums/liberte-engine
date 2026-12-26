#pragma once
// A clip while it is edited, and all that is done to its keys. A joint goes by its number and one of its curves by its
// channel, so that the thousands of keys of a clip can be gone through in every picture. Neither a window nor a file is
// known here: what became different goes to the asset as commands (CurvesBetween).
#include "Engine/Animation/AnimationCurves.h"
#include "Engine/Core/Json.h"

#include <functional>
#include <memory>
#include <set>
#include <span>

namespace Engine::Editor
{

enum class JointPart : uint8_t
{
	Position, // Metres.
	Rotation, // Degrees.
	Scale,
};
inline constexpr std::array s_JointParts = {JointPart::Position, JointPart::Rotation, JointPart::Scale};
inline constexpr int s_ChannelCount = 9; // Position X, Y and Z, Rotation X, Y and Z, Scale X, Y and Z.

constexpr JointPart PartOf(int channel)
{
	return static_cast<JointPart>(channel / 3);
}
const char* NameOf(JointPart part);
const char* NameOfChannel(int channel);  // "Rotation X"
const char* CurveOfChannel(int channel); // "Rotation.X", as commands call it.
std::optional<int> ChannelOfCurve(std::string_view curve);
CurvesXyz& PartOf(JointCurves& joint, JointPart part);
const CurvesXyz& PartOf(const JointCurves& joint, JointPart part);

struct ChannelRef
{
	int Joint = 0;
	int Channel = 0;
	auto operator<=>(const ChannelRef&) const = default;
};
struct KeyRef // Goes by its time: a curve has no two keys at the same.
{
	int Joint = 0;
	int Channel = 0;
	float Seconds = 0;
	auto operator<=>(const KeyRef&) const = default;
	ChannelRef On() const { return {Joint, Channel}; }
};

class KeySet // Of keys that are chosen, by joint, channel and time.
{
public:
	bool Has(const KeyRef& key) const { return std::ranges::binary_search(m_Keys, key); }
	void Add(const KeyRef& key);
	void Remove(const KeyRef& key);
	void Clear() { m_Keys.clear(); }
	bool IsEmpty() const { return m_Keys.empty(); }
	size_t Count() const { return m_Keys.size(); }
	std::span<const KeyRef> All() const { return m_Keys; }
	bool operator==(const KeySet&) const = default;

private:
	std::vector<KeyRef> m_Keys;
};

// The handle on one side of a key, if there is one to pull there.
struct SeenHandle
{
	vec2 To{0.0f};           // From the key, in seconds and in the curve's values.
	bool IsStraight = false; // The way is none yet that goes by its handles. It becomes one when this is pulled.
};
std::optional<SeenHandle> HandleOf(const Curve& curve, size_t key, bool isOut);

struct CopiedKey
{
	std::string Joint;
	int Channel = 0;
	CurveKey Key;
};

class ClipDoc
{
public:
	struct Joint
	{
		std::string Name;
		int Parent = -1;
		Placement Rest;
	};

	ClipDoc() = default;
	// `skeleton`: the clip's own. Without one there are only the joints that it moves.
	ClipDoc(AnimationCurves curves, const Skeleton* skeleton);

	const AnimationCurves& Curves() const { return m_Curves; }
	float Seconds() const { return m_Curves.Seconds; }
	const std::vector<Joint>& Joints() const { return m_Joints; }
	int Find(std::string_view joint) const; // -1: there is none.
	const Curve& CurveOf(ChannelRef channel) const;
	const CurveKey* KeyOf(const KeyRef& key) const;                 // Null: it is gone.
	const CurveKey* KeyAt(ChannelRef channel, float seconds) const; // Null: there is none at that time.
	bool HasKeys(int joint) const;
	bool HasKeys(int joint, JointPart part) const;

	// The numbers of a part, as its curves show them. One that has none stands as the joint rests.
	vec3 ValuesOf(int joint, JointPart part, float seconds) const;
	// Where it has the joint of a skeleton that it is shown on. `values`: in place of what the curves say.
	Placement PlaceOf(
		int joint, const Placement& rest, float seconds, const std::array<std::optional<vec3>, 3>& values = {}) const;

	// --- changing it ---

	// On X, Y and Z of a part. Those that are there already only get the value.
	void SetKey(int joint, JointPart part, float seconds, vec3 values);
	void Remove(const KeySet& keys);
	// Each goes where `to` says, and the others that it lands on give way. Returns the same keys where they are now.
	// `copies`: they stay, and copies of them go.
	KeySet Move(const KeySet& keys, const std::function<void(const KeyRef& key, float& seconds, float& value)>& to,
		bool copies = false);
	// Away from a time and a value or towards them, with their handles; past them they are mirrored. No key comes to
	// lie outside of the clip. `snap`: where a time goes from there.
	KeySet Scale(const KeySet& keys, float seconds, float bySeconds, float value, float byValues,
		const std::function<float(float)>& snap = {});
	// To the other side of a time or of a value, or both. Nothing is done if one of them would leave the clip.
	std::optional<KeySet> Mirror(const KeySet& keys, std::optional<float> seconds, std::optional<float> value);
	// Where its end is, from the key. The other one, if it has to stay in line with it, only turns. `steepness`: how
	// much of a value looks as long as a second.
	void MoveHandle(const KeyRef& key, bool isOut, vec2 to, float steepness);
	void SetWay(const KeySet& keys, KeyWay way);
	void SetEase(const KeySet& keys, KeyEase ease);
	void SetHandles(const KeySet& keys, HandleKind kind); // Makes curves of the ways on both sides of the keys.
	// How it does go on: a Turn whose three curves have not their keys at the same times is straight.
	KeyWay WayOf(const KeyRef& key) const;
	std::vector<CopiedKey> Copy(const KeySet& keys) const;
	// The first of them comes to lie at the time. What has no place in this clip is left out.
	KeySet Paste(std::span<const CopiedKey> keys, float seconds);

	struct Thinned
	{
		size_t Before = 0, After = 0;  // Keys.
		float Degrees = 0, Metres = 0; // By which the curves are off at most.
	};
	// Curves with fewer keys that are off by no more than this at every half frame, each joint seen by itself.
	Thinned Thin(std::span<const int> joints, float degrees, float metres);

private:
	JointCurves& Own(int joint); // Its curves, which it gets if it had none.
	void Reindex();
	template <class Change>
	KeySet Rebuild(const KeySet& keys, bool copies, Change&& change);

	AnimationCurves m_Curves;
	std::vector<Joint> m_Joints;
	std::vector<int> m_Indices; // Of each joint, in m_Curves.Joints. -1: it has no curves.
};

// As the arguments "Curves" of Animation.SetCurves: those that are different in `after`. Empty: none is.
Json CurvesBetween(const ClipDoc& before, const ClipDoc& after);

} // namespace Engine::Editor
