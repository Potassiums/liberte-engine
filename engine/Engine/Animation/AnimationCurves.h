#pragma once
// A clip as it is edited: for each number of a joint a curve with its keys. Baked into an Animation, which plays much
// faster.
#include "Engine/Animation/Animation.h"
#include "Engine/Reflect/Type.h"

#include <optional>

namespace Engine
{

enum class KeyWay : uint8_t // How a curve goes on from a key to the next.
{
	Linear,
	Constant,
	Curve,
	Turn,
	// Eased, from the weakest to the strongest: slow at one end or at both, as KeyEase says.
	Sinusoidal,
	Quadratic,
	Cubic,
	Quartic,
	Quintic,
	Exponential,
	Circular,
	// The same with a movement of their own.
	Back,
	Bounce,
	Elastic,
};
void Describe(EnumBuilder<KeyWay>& type);

enum class KeyEase : uint8_t // At which end an eased way is slow, or has its movement.
{
	Automatic, // Back, Bounce and Elastic at the next key, the others at this one.
	In,
	Out,
	InOut,
};
void Describe(EnumBuilder<KeyEase>& type);

constexpr bool IsEased(KeyWay way)
{
	return way >= KeyWay::Sinusoidal;
}
// Never Automatic.
constexpr KeyEase EaseOf(KeyWay way, KeyEase ease)
{
	return ease != KeyEase::Automatic ? ease : way >= KeyWay::Back ? KeyEase::Out : KeyEase::In;
}
// How much of the way from a key to the next is done after a share of its time, both from 0 to 1. A Curve is taken as
// one that is level at both ends.
float Eased(KeyWay way, KeyEase ease, float share);

enum class HandleKind : uint8_t // How steeply a curve reaches or leaves a key.
{
	AutoClamped,
	Auto,
	Vector,
	Flat,
	Aligned,
	Free,
};
void Describe(EnumBuilder<HandleKind>& type);

struct CurveKey
{
	float Seconds = 0;
	float Value = 0;
	KeyWay Way = KeyWay::Linear;
	HandleKind In = HandleKind::AutoClamped;
	HandleKind Out = HandleKind::AutoClamped;
	// Where the handles end, from the key; only of those that are laid by hand (Aligned and Free).
	float InSeconds = 0;
	float InValue = 0;
	float OutSeconds = 0;
	float OutValue = 0;
	KeyEase Ease = KeyEase::Automatic;
	bool operator==(const CurveKey&) const = default;
};
void Describe(StructBuilder<CurveKey>& type);
using Curve = std::vector<CurveKey>; // By time.

struct CurvesXyz
{
	Curve X;
	Curve Y;
	Curve Z;
	Curve& operator[](int axis) { return axis == 0 ? X : axis == 1 ? Y : Z; }
	const Curve& operator[](int axis) const { return axis == 0 ? X : axis == 1 ? Y : Z; }
	bool IsEmpty() const { return X.empty() && Y.empty() && Z.empty(); }
};
void Describe(StructBuilder<CurvesXyz>& type);

struct JointCurves
{
	std::string Joint;
	// How the joint stands without the clip. A curve without keys has this value, if one of the other two has some.
	vec3 RestPosition{0.0f};
	quat RestRotation{1.0f, 0.0f, 0.0f, 0.0f};
	vec3 RestScale{1.0f};
	CurvesXyz Position;
	CurvesXyz Rotation; // Degrees as in FromEulerDegrees, in the joint's own axes, from how it rests.
	CurvesXyz Scale;
};
void Describe(StructBuilder<JointCurves>& type);

void Describe(StructBuilder<AnimationEvent>& type);

struct AnimationCurves
{
	AssetId Skeleton;
	float Seconds = 1;
	float FramesPerSecond = 30;
	bool IsLocked = false; // The editor changes nothing of it, see EditContext::ChangeAsset.
	std::vector<JointCurves> Joints;
	std::vector<AnimationEvent> Events;

	JointCurves* Find(std::string_view joint);
};
void Describe(StructBuilder<AnimationCurves>& type);

// Keys that are nearer to each other than this are one.
inline constexpr float SameKeySeconds = 0.0005f;

struct KeyHandles
{
	vec2 In{0.0f}; // From the key: seconds and value.
	vec2 Out{0.0f};
};
KeyHandles HandlesOf(const Curve& curve, size_t key);
// `otherwise`: of a curve without keys.
float ValueAt(const Curve& curve, float seconds, float otherwise);
// The angles or lengths of one of the three parts of a joint, as they are in the curves.
vec3 ValuesAt(const CurvesXyz& curves, float seconds, vec3 otherwise);
Placement PlacementAt(const JointCurves& joint, float seconds);

// Gives the key there the value, or puts one there. A new one goes on like the one before it, and where handles were
// laid by hand they are cut, so that the curve stays as it was if it already had the value.
CurveKey& SetKey(Curve& curve, float seconds, float value);
// The same for one of three. Where these need their keys at the same times, for KeyWay::Turn, the other two get one as
// well, with the values they had. `way` and `ease`: how it goes on; none: as before.
void SetKey(CurvesXyz& curves, int axis, float seconds, float value, std::optional<KeyWay> way = {},
	std::optional<KeyEase> ease = {});
// Those from the one time to the other. How many there were.
size_t RemoveKeys(Curve& curve, float from, float to);

Animation Bake(const AnimationCurves& curves);
AnimationCurves ToCurves(const Animation& animation);

AssetImporter MakeAnimationImporter(); // ".animation"

} // namespace Engine
