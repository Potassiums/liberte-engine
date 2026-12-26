// Keys for the other side of a figure, without a window.
#include "Editor/Animation/ClipFlip.h"
#include "Engine/Animation/Skeleton.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

constexpr int Hips = 0, LeftArm = 3, LeftHand = 4, RightArm = 7, RightHand = 8;
constexpr int PositionX = 0, PositionY = 1, RotationX = 3, RotationY = 4, RotationZ = 5, ScaleX = 6, ScaleY = 7;
const mat3 s_Mirror(-1, 0, 0, 0, 1, 0, 0, 0, 1);
constexpr std::array s_KeyTimes = {0.0f, 0.3f, 0.7f, 1.0f};

struct FigureJoint
{
	const char* Name;
	int Parent;
	vec3 Place; // At rest, in the figure.
};
// A thumb and a finger, so that it shows how a hand is turned.
constexpr std::array<FigureJoint, 11> s_Figure = {{{"Hips", -1, {0, 1, 0}}, {"Spine", 0, {0, 1.3f, 0.02f}},
	{"Head", 1, {0, 1.7f, 0.05f}}, {"LeftArm", 1, {0.2f, 1.5f, 0}}, {"LeftHand", 3, {0.6f, 1.2f, 0.1f}},
	{"LeftThumb", 4, {0.62f, 1.15f, 0.18f}}, {"LeftFinger", 4, {0.7f, 1.05f, 0.1f}}, {"RightArm", 1, {-0.2f, 1.5f, 0}},
	{"RightHand", 7, {-0.6f, 1.2f, 0.1f}}, {"RightThumb", 8, {-0.62f, 1.15f, 0.18f}},
	{"RightFinger", 8, {-0.7f, 1.05f, 0.1f}}}};

// Its joints lie where they always do. `axes`: how those of each are turned in the figure.
Skeleton FigureWith(const std::array<quat, s_Figure.size()>& axes)
{
	Skeleton out;
	for (size_t i = 0; i < s_Figure.size(); i++)
	{
		const FigureJoint& joint = s_Figure[i];
		const size_t parent = static_cast<size_t>(joint.Parent);
		const quat above = joint.Parent < 0 ? quat(1, 0, 0, 0) : glm::conjugate(axes[parent]);
		const vec3 from = joint.Parent < 0 ? vec3(0) : s_Figure[parent].Place;
		out.Joints.push_back({joint.Name, joint.Parent,
			{.Position = above * (joint.Place - from), .Rotation = glm::normalize(above * axes[i])}});
	}
	return out;
}

// The arms have axes of their own, and those on the right are what a mirror shows of the left ones. Of each an odd
// number points the other way, because a mirror makes left-handed axes: X, or of the hands all three.
Skeleton MirroredFigure()
{
	std::array<quat, s_Figure.size()> axes;
	axes.fill(quat(1, 0, 0, 0));
	for (size_t i = LeftArm; i < RightArm; i++)
	{
		axes[i] = FromEulerDegrees(vec3(20 * float(i), -35, 50));
		axes[i + 4] = glm::quat_cast(s_Mirror * glm::mat3_cast(axes[i]) * (i == LeftHand ? mat3(-1.0f) : s_Mirror));
	}
	return FigureWith(axes);
}

Skeleton WorldAlignedFigure()
{
	std::array<quat, s_Figure.size()> axes;
	axes.fill(quat(1, 0, 0, 0));
	return FigureWith(axes);
}

Skeleton OddFigure()
{
	std::array<quat, s_Figure.size()> axes;
	for (size_t i = 0; i < axes.size(); i++)
		axes[i] = FromEulerDegrees(vec3(17 * float(i) - 60, 71 * float(i) + 10, 120 - 43 * float(i)));
	return FigureWith(axes);
}

// Every joint turns, and the hips and the hands move as well, each in a way of its own.
ClipDoc Dance(const Skeleton& figure, std::vector<JointCurves> joints = {})
{
	AnimationCurves curves;
	curves.Seconds = 1;
	curves.Joints = std::move(joints);
	ClipDoc doc(std::move(curves), &figure);
	for (int joint = 0; joint < static_cast<int>(s_Figure.size()); joint++)
		for (size_t key = 0; key < s_KeyTimes.size(); key++)
		{
			const float a = float(joint) + 1, b = float(key) * 1.7f + a;
			doc.SetKey(joint, JointPart::Rotation, s_KeyTimes[key],
				vec3(50 * std::sin(b), 40 * std::cos(b * 1.3f), 60 * std::sin(b * 0.7f + 1)));
			if (joint == Hips || joint == LeftHand || joint == RightHand)
				doc.SetKey(joint, JointPart::Position, s_KeyTimes[key],
					figure.Joints[static_cast<size_t>(joint)].Rest.Position +
						0.1f * vec3(std::sin(b), std::cos(b), std::sin(2 * b)));
		}
	return doc;
}

std::vector<CopiedKey> AllOf(const ClipDoc& doc)
{
	KeySet keys;
	for (int joint = 0; joint < static_cast<int>(doc.Joints().size()); joint++)
		for (int channel = 0; channel < s_ChannelCount; channel++)
			for (const CurveKey& key : doc.CurveOf({joint, channel}))
				keys.Add({joint, channel, key.Seconds});
	return doc.Copy(keys);
}

// Where its joints are in the figure.
std::vector<vec3> PlacesOf(const ClipDoc& doc, const Skeleton& figure, float seconds)
{
	std::vector<mat4> places;
	std::vector<vec3> out;
	for (size_t i = 0; i < figure.Joints.size(); i++)
	{
		const mat4 own = ToMatrix(doc.PlaceOf(static_cast<int>(i), figure.Joints[i].Rest, seconds));
		const int parent = figure.Joints[i].Parent;
		places.push_back(parent < 0 ? own : places[static_cast<size_t>(parent)] * own);
		out.push_back(vec3(places.back()[3]));
	}
	return out;
}

// By how much a joint is farthest from where its partner's mirror image was.
float WorstOf(const Skeleton& figure, const ClipDoc& before, const ClipDoc& after, std::span<const float> times)
{
	float worst = 0;
	for (const float seconds : times)
	{
		const std::vector<vec3> was = PlacesOf(before, figure, seconds), is = PlacesOf(after, figure, seconds);
		for (size_t i = 0; i < was.size(); i++)
		{
			const int other = figure.Find(NameOnOtherSide(figure.Joints[i].Name));
			REQUIRE_GE(other, 0);
			worst = std::max(worst, glm::distance(is[static_cast<size_t>(other)], s_Mirror * was[i]));
		}
	}
	return worst;
}

ClipDoc FlippedDoc(const ClipDoc& doc)
{
	ClipDoc out = doc;
	const std::vector<CopiedKey> keys = Flipped(doc, AllOf(doc));
	CHECK_EQ(out.Paste(keys, 0).Count(), keys.size());
	return out;
}

} // namespace

TEST_SUITE_BEGIN("ClipFlip");

TEST_CASE("A joint's name leads to the one on the other side, and back")
{
	const std::pair<const char*, const char*> pairs[] = {{"LeftArm", "RightArm"}, {"leftArm", "rightArm"},
		{"LEFT_ARM", "RIGHT_ARM"}, {"LEFTArm", "RIGHTArm"}, {"Arm.L", "Arm.R"}, {"arm_l", "arm_r"}, {"arm-L", "arm-R"},
		{"L_Arm", "R_Arm"}, {"l_arm", "r_arm"}, {"L", "R"}, {"left", "right"},
		{"mixamorig:LeftHand", "mixamorig:RightHand"}, {"Bip01 L Hand", "Bip01 R Hand"},
		{"Finger.L.001", "Finger.R.001"}, {"Finger_L_01", "Finger_R_01"}, {"UpperLeftArm", "UpperRightArm"},
		{"IKLeftFoot", "IKRightFoot"}, {"foot left2", "foot right2"}, {"LeftEyeCorner.R", "RightEyeCorner.L"}};
	for (const auto& [left, right] : pairs)
	{
		CHECK_EQ(NameOnOtherSide(left), right);
		CHECK_EQ(NameOnOtherSide(right), left);
	}
	for (const char* name : {"", "Hips", "Lung", "Root", "Ruler", "Tail", "Bright", "BRIGHT", "Cleft", "Upright",
			 "Lefty", "Rightmost", "ArmL", "L2", "Spine.001", "leftover"})
		CHECK_EQ(NameOnOtherSide(name), name);
}

TEST_CASE("Between arms whose axes are mirrored too only signs change")
{
	const Skeleton figure = MirroredFigure();
	const ClipDoc doc = Dance(figure);
	const CurveKey key{.Seconds = 0.4f,
		.Value = 30,
		.Way = KeyWay::Curve,
		.In = HandleKind::Free,
		.Out = HandleKind::Aligned,
		.InSeconds = -0.1f,
		.InValue = 4,
		.OutSeconds = 0.05f,
		.OutValue = -2};
	CurveKey minus = key;
	minus.Value = -30;
	minus.InValue = -4;
	minus.OutValue = 2;
	const std::vector<CopiedKey> flipped =
		Flipped(doc, {{"RightArm", RotationZ, key}, {"LeftArm", RotationX, key}, {"LeftArm", RotationY, key},
						 {"LeftArm", ScaleX, key}, {"LeftHand", RotationY, key}, {"Hips", RotationX, key},
						 {"Hips", RotationZ, key}, {"Hips", PositionX, key}});
	REQUIRE_EQ(flipped.size(), 8);
	const auto check = [&](size_t at, const char* joint, int channel, const CurveKey& expected)
	{
		CHECK_EQ(flipped[at].Joint, joint);
		CHECK_EQ(flipped[at].Channel, channel);
		CHECK(flipped[at].Key == expected);
	};
	check(0, "Hips", PositionX, minus);
	check(1, "Hips", RotationX, key);
	check(2, "Hips", RotationZ, minus);
	check(3, "LeftArm", RotationZ, minus);
	check(4, "RightArm", RotationX, key);
	check(5, "RightArm", RotationY, minus);
	check(6, "RightArm", ScaleX, key);
	check(7, "RightHand", RotationY, key);

	// So it is exact on the whole way, and not only at the keys.
	const std::array times = {0.0f, 0.11f, 0.3f, 0.42f, 0.7f, 0.93f, 1.0f};
	CHECK_LT(WorstOf(figure, doc, FlippedDoc(doc), times), 1e-3f);
}

TEST_CASE("Flipped twice they are the same keys again")
{
	const Skeleton figure = MirroredFigure();
	const ClipDoc doc = Dance(figure);
	const std::vector<CopiedKey> keys = AllOf(doc), again = Flipped(doc, Flipped(doc, keys));
	REQUIRE_EQ(again.size(), keys.size());
	for (size_t i = 0; i < keys.size(); i++)
	{
		CHECK_EQ(again[i].Joint, keys[i].Joint);
		CHECK_EQ(again[i].Channel, keys[i].Channel);
		CurveKey key = again[i].Key;
		CHECK_EQ(key.Value, doctest::Approx(keys[i].Key.Value));
		key.Value = keys[i].Key.Value;
		CHECK(key == keys[i].Key);
	}
}

TEST_CASE("Arms whose axes are those of the figure on both sides are mirrored on the whole way")
{
	const Skeleton figure = WorldAlignedFigure();
	const ClipDoc doc = Dance(figure);
	const std::array times = {0.0f, 0.2f, 0.3f, 0.5f, 0.7f, 0.8f, 1.0f};
	CHECK_LT(WorstOf(figure, doc, FlippedDoc(doc), times), 1e-3f);
	CHECK_EQ(Flipped(doc, AllOf(doc)).size(), AllOf(doc).size());
}

TEST_CASE("Whichever way the axes lie, a figure is mirrored at the times of the keys")
{
	const Skeleton figure = OddFigure();
	const ClipDoc doc = Dance(figure), flipped = FlippedDoc(doc);
	CHECK_LT(WorstOf(figure, doc, flipped, s_KeyTimes), 1e-3f);
	CHECK_LT(WorstOf(figure, flipped, FlippedDoc(flipped), s_KeyTimes), 1e-3f);

	// Of one curve alone all three come out of it, with what the clip says of the others.
	const CurveKey key{
		.Seconds = 0.3f, .Value = doc.ValuesOf(LeftArm, JointPart::Rotation, 0.3f).x, .Way = KeyWay::Constant};
	const std::vector<CopiedKey> one = Flipped(doc, {{"LeftArm", RotationX, key}, {"LeftArm", ScaleX, key}});
	REQUIRE_EQ(one.size(), 4);
	vec3 degrees(0);
	for (int axis = 0; axis < 3; axis++)
	{
		const CopiedKey& copied = one[static_cast<size_t>(axis)];
		CHECK_EQ(copied.Joint, "RightArm");
		CHECK_EQ(copied.Channel, RotationX + axis);
		CHECK_EQ(copied.Key.Seconds, 0.3f);
		CHECK_EQ(copied.Key.Way, KeyWay::Constant);
		degrees[axis] = copied.Key.Value;
	}
	const quat whole = FromEulerDegrees(flipped.ValuesOf(RightArm, JointPart::Rotation, 0.3f));
	CHECK_EQ(glm::abs(glm::dot(FromEulerDegrees(degrees), whole)), doctest::Approx(1));
	CHECK_EQ(one[3].Channel, ScaleX); // It has no counterpart, so it stays.
	CHECK(one[3].Key == key);
}

TEST_CASE("Angles that a clip counts from elsewhere than its skeleton does")
{
	const Skeleton figure = MirroredFigure();
	const Placement& rest = figure.Joints[LeftArm].Rest;
	const ClipDoc doc = Dance(figure, {{.Joint = "LeftArm",
										  .RestPosition = rest.Position,
										  .RestRotation = rest.Rotation * FromEulerDegrees(vec3(25, -10, 40))}});
	CHECK_LT(WorstOf(figure, doc, FlippedDoc(doc), s_KeyTimes), 1e-3f);
}

TEST_CASE("More than half a circle from key to key stays that much between arms that are not quite the same")
{
	Skeleton figure = MirroredFigure();
	quat& rest = figure.Joints[RightArm].Rest.Rotation;
	rest = rest * FromEulerDegrees(vec3(0, 1, 0.5f));
	const std::vector<CopiedKey> flipped = Flipped(ClipDoc({}, &figure),
		{{"LeftArm", RotationY, {.Seconds = 0, .Value = 0}}, {"LeftArm", RotationY, {.Seconds = 1, .Value = 270}}});
	REQUIRE_EQ(flipped.size(), 6);
	CHECK_EQ(flipped[2].Channel, RotationY);
	CHECK_EQ(flipped[2].Key.Value, doctest::Approx(0).epsilon(0.01));
	CHECK_EQ(flipped[3].Key.Value, doctest::Approx(-270).epsilon(0.02));
}

TEST_CASE("Axes that lie along other ones than on the other side change places")
{
	std::array<quat, s_Figure.size()> axes;
	axes.fill(quat(1, 0, 0, 0));
	axes[RightArm] = FromEulerDegrees(vec3(0, 0, 90));
	const Skeleton figure = FigureWith(axes);
	const ClipDoc doc = Dance(figure);
	const CurveKey key{.Seconds = 0.5f, .Value = 0.5f, .Way = KeyWay::Curve, .Out = HandleKind::Free, .OutValue = 2};
	const std::vector<CopiedKey> flipped = Flipped(doc, {{"LeftArm", ScaleX, key}, {"LeftHand", PositionX, key}});
	REQUIRE_EQ(flipped.size(), 2);
	CHECK_EQ(flipped[0].Joint, "RightArm");
	CHECK_EQ(flipped[0].Channel, ScaleY);
	CHECK(flipped[0].Key == key);
	CHECK_EQ(flipped[1].Joint, "RightHand");
	CHECK_EQ(flipped[1].Channel, PositionY);
	CHECK_EQ(flipped[1].Key.Value, doctest::Approx(0.5));
	CHECK_EQ(flipped[1].Key.OutValue, 2);
	CHECK_LT(WorstOf(figure, doc, FlippedDoc(doc), s_KeyTimes), 1e-3f);
}

TEST_CASE("Keys without a joint to go to are left out")
{
	Skeleton figure = MirroredFigure();
	figure.Joints.resize(RightHand); // Nothing below the right arm.
	const ClipDoc doc({}, &figure);
	const CurveKey key{.Seconds = 0.5f, .Value = 10};
	const std::vector<CopiedKey> flipped =
		Flipped(doc, {{"LeftHand", RotationX, key}, {"LeftArm", RotationX, key}, {"Tail", RotationX, key}});
	REQUIRE_EQ(flipped.size(), 1);
	CHECK_EQ(flipped[0].Joint, "RightArm");
	CHECK(Flipped(doc, {{"LeftThumb", RotationX, key}}).empty());
	CHECK(Flipped(doc, {}).empty());
	CHECK(Flipped({}, {{"LeftArm", RotationX, key}}).empty());
}

TEST_SUITE_END();
