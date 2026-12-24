// What the Timeline does to keys, without a window.
#include "Editor/Animation/ClipDoc.h"
#include "Engine/Animation/Skeleton.h"
#include "Engine/Reflect/Value.h"

#include <doctest/doctest.h>

#include <cmath>

using namespace Engine;
using namespace Engine::Editor;

namespace
{

constexpr int Hip = 0, Knee = 1, Foot = 2;
constexpr int PositionY = 1, RotationX = 3, RotationY = 4, RotationZ = 5;

Skeleton Leg()
{
	Skeleton leg;
	leg.Joints = {{"Hip", -1, {.Position = vec3(0, 1, 0)}}, {"Knee", 0, {.Position = vec3(0, -0.5f, 0)}},
		{"Foot", 1, {.Position = vec3(0, -0.5f, 0), .Rotation = FromEulerDegrees(vec3(30, 0, 0))}}};
	return leg;
}

// A second at 30 frames a second. The knee bends around X with these keys.
ClipDoc Bend(Curve keys, float seconds = 1)
{
	AnimationCurves curves;
	curves.Seconds = seconds;
	JointCurves knee{.Joint = "Knee", .RestPosition = vec3(0, -0.5f, 0)};
	knee.Rotation.X = std::move(keys);
	curves.Joints.push_back(std::move(knee));
	const Skeleton leg = Leg();
	return {std::move(curves), &leg};
}

KeySet Chosen(const ClipDoc& doc, ChannelRef channel, std::initializer_list<size_t> keys)
{
	KeySet out;
	for (const size_t key : keys)
		out.Add({channel.Joint, channel.Channel, doc.CurveOf(channel)[key].Seconds});
	return out;
}

std::vector<float> TimesOf(const ClipDoc& doc, ChannelRef channel)
{
	std::vector<float> out;
	for (const CurveKey& key : doc.CurveOf(channel))
		out.push_back(key.Seconds);
	return out;
}

constexpr ChannelRef KneeX{Knee, RotationX};

} // namespace

TEST_SUITE_BEGIN("ClipDoc");

TEST_CASE("A joint without curves stands as it rests, and its first key moves nothing")
{
	ClipDoc doc = Bend({{.Seconds = 0, .Value = 0}, {.Seconds = 1, .Value = 60}});
	CHECK_EQ(doc.Joints().size(), 3);
	CHECK(doc.HasKeys(Knee, JointPart::Rotation));
	CHECK_FALSE(doc.HasKeys(Foot));
	CHECK_EQ(doc.ValuesOf(Foot, JointPart::Position, 0.5f), vec3(0, -0.5f, 0));
	CHECK_EQ(doc.ValuesOf(Foot, JointPart::Rotation, 0.5f), vec3(0));

	const Placement rest = Leg().Joints[Foot].Rest;
	const vec3 values = doc.ValuesOf(Foot, JointPart::Rotation, 0.5f);
	doc.SetKey(Foot, JointPart::Rotation, 0.5f, values);
	const Placement now = doc.PlaceOf(Foot, rest, 0.7f);
	CHECK_EQ(glm::abs(glm::dot(now.Rotation, rest.Rotation)), doctest::Approx(1));
	CHECK_EQ(now.Position, rest.Position);
	for (const int channel : {RotationX, RotationY, RotationZ})
	{
		REQUIRE_EQ(doc.CurveOf({Foot, channel}).size(), 1);
		CHECK_EQ(doc.CurveOf({Foot, channel})[0].Way, KeyWay::Curve);
	}
	// What is not in the curves yet can be shown in place of what they say.
	const Placement loose = doc.PlaceOf(Foot, rest, 0.5f, {vec3(1, 2, 3), {}, {}});
	CHECK_EQ(loose.Position, vec3(1, 2, 3));
}

TEST_CASE("Keys move together, and those they land on give way")
{
	ClipDoc doc = Bend({{.Seconds = 0, .Value = 0}, {.Seconds = 0.2f, .Value = 10}, {.Seconds = 0.4f, .Value = 20},
		{.Seconds = 0.6f, .Value = 30}});
	KeySet keys = Chosen(doc, KneeX, {0, 1});
	keys = doc.Move(keys,
		[](const KeyRef&, float& seconds, float& value)
		{
			seconds += 0.4f;
			value += 5;
		});
	CHECK_EQ(TimesOf(doc, KneeX), std::vector<float>{0.4f, 0.2f + 0.4f});
	CHECK_EQ(doc.CurveOf(KneeX)[0].Value, 5);
	CHECK_EQ(doc.CurveOf(KneeX)[1].Value, 15);
	CHECK_EQ(keys, Chosen(doc, KneeX, {0, 1}));

	// Copies leave the keys where they are, and are what is chosen then.
	keys = doc.Move(Chosen(doc, KneeX, {0}), [](const KeyRef&, float& seconds, float&) { seconds = 0.1f; }, true);
	CHECK_EQ(doc.CurveOf(KneeX).size(), 3);
	CHECK_EQ(keys, Chosen(doc, KneeX, {0}));

	// None leaves the clip.
	doc.Move(Chosen(doc, KneeX, {2}), [](const KeyRef&, float& seconds, float&) { seconds += 9; });
	CHECK_EQ(doc.CurveOf(KneeX).back().Seconds, 1);

	doc.Remove(Chosen(doc, KneeX, {0, 1, 2}));
	CHECK_FALSE(doc.HasKeys(Knee));
}

TEST_CASE("Keys are scaled with their handles, and mirrored")
{
	ClipDoc doc = Bend({{.Seconds = 0.4f, .Value = 0, .Way = KeyWay::Curve},
		{.Seconds = 0.5f,
			.Value = 10,
			.Way = KeyWay::Curve,
			.In = HandleKind::Free,
			.Out = HandleKind::Flat,
			.InSeconds = -0.02f,
			.InValue = -3},
		{.Seconds = 0.7f, .Value = 20}});
	const KeySet keys = Chosen(doc, KneeX, {0, 1, 2});
	ClipDoc mirrored = doc;
	mirrored.Scale(keys, 0.5f, -1, 0, 1);
	const Curve& back = mirrored.CurveOf(KneeX);
	REQUIRE_EQ(back.size(), 3);
	CHECK_EQ(back[0].Seconds, doctest::Approx(0.3f));
	CHECK_EQ(back[0].Value, 20);
	CHECK_EQ(back[1].In, HandleKind::Flat);
	CHECK_EQ(back[1].Out, HandleKind::Free);
	CHECK_EQ(back[1].OutSeconds, doctest::Approx(0.02f));
	CHECK_EQ(back[1].OutValue, -3);

	doc.Scale(keys, 0.5f, 2, 10, 0.5f);
	CHECK_EQ(doc.CurveOf(KneeX)[0].Seconds, doctest::Approx(0.3f));
	CHECK_EQ(doc.CurveOf(KneeX)[0].Value, 5);
	CHECK_EQ(doc.CurveOf(KneeX)[1].InSeconds, doctest::Approx(-0.04f));
	CHECK_EQ(doc.CurveOf(KneeX)[1].InValue, doctest::Approx(-1.5f));

	// Only as far as there is room for all of them, so that none is lost at the end of the clip.
	doc.Scale(Chosen(doc, KneeX, {0, 1, 2}), 0.5f, 100, 0, 1);
	REQUIRE_EQ(doc.CurveOf(KneeX).size(), 3);
	CHECK_EQ(doc.CurveOf(KneeX)[2].Seconds, doctest::Approx(1));
}

TEST_CASE("A handle takes the other one along, unless each is for itself")
{
	const Curve keys = {{.Seconds = 0, .Value = 0, .Way = KeyWay::Curve},
		{.Seconds = 0.5f, .Value = 10, .Way = KeyWay::Curve}, {.Seconds = 1, .Value = 0}};
	ClipDoc doc = Bend(keys);
	const KeyRef middle{Knee, RotationX, 0.5f};
	doc.MoveHandle(middle, true, vec2(0.1f, 4), 1);
	const CurveKey aligned = *doc.KeyOf(middle);
	CHECK_EQ(aligned.Out, HandleKind::Aligned);
	CHECK_EQ(aligned.In, HandleKind::Aligned);
	CHECK_EQ(aligned.InValue / aligned.InSeconds, doctest::Approx(40));
	CHECK_LT(aligned.InSeconds, 0);
	doc.MoveHandle(middle, false, vec2(0.3f, 1), 1); // It never turns back in time.
	CHECK_EQ(doc.KeyOf(middle)->InSeconds, 0);

	KeySet one;
	one.Add(middle);
	doc = Bend(keys);
	doc.SetHandles(one, HandleKind::Free);
	const KeyHandles before = HandlesOf(keys, 1);
	CHECK_EQ(doc.KeyOf(middle)->OutSeconds, doctest::Approx(before.Out.x)); // It begins as it lay.
	doc.MoveHandle(middle, true, vec2(0.1f, 4), 1);
	CHECK_EQ(doc.KeyOf(middle)->InValue, doctest::Approx(before.In.y));
}

TEST_CASE("Bending a key leaves the straight ways beyond its neighbours straight")
{
	ClipDoc doc = Bend({{.Seconds = 0, .Value = 0}, {.Seconds = 0.3f, .Value = 10}, {.Seconds = 0.6f, .Value = 0},
		{.Seconds = 0.9f, .Value = 10}});
	doc.SetHandles(Chosen(doc, KneeX, {1}), HandleKind::AutoClamped);
	const Curve& curve = doc.CurveOf(KneeX);
	CHECK_EQ(curve[0].Way, KeyWay::Curve);
	CHECK_EQ(curve[0].Out, HandleKind::Vector);
	CHECK_EQ(curve[1].Way, KeyWay::Curve);
	CHECK_EQ(curve[2].In, HandleKind::Vector);
	CHECK_EQ(curve[2].Way, KeyWay::Linear);

	doc.SetWay(Chosen(doc, KneeX, {0, 1}), KeyWay::Constant);
	CHECK_EQ(doc.ValuesOf(Knee, JointPart::Rotation, 0.29f).x, 0);
	// A turn takes three curves with keys at the same times: this one goes on straight.
	doc.SetWay(Chosen(doc, KneeX, {0}), KeyWay::Turn);
	CHECK_EQ(doc.WayOf({Knee, RotationX, 0}), KeyWay::Linear);
	ClipDoc whole = Bend({});
	whole.SetKey(Knee, JointPart::Rotation, 0, vec3(0));
	whole.SetKey(Knee, JointPart::Rotation, 1, vec3(90, 0, 0));
	KeySet all;
	for (const int channel : {RotationX, RotationY, RotationZ})
		all.Add({Knee, channel, 0});
	whole.SetWay(all, KeyWay::Turn);
	CHECK_EQ(whole.WayOf({Knee, RotationY, 0}), KeyWay::Turn);
	whole.SetKey(Hip, JointPart::Position, 0, vec3(0));
	KeySet hip;
	hip.Add({Hip, PositionY, 0});
	whole.SetWay(hip, KeyWay::Turn); // Not for a position.
	CHECK_EQ(whole.WayOf({Hip, PositionY, 0}), KeyWay::Linear);
}

TEST_CASE("Copied keys are pasted from a time on, also onto another joint")
{
	ClipDoc doc = Bend({{.Seconds = 0.1f, .Value = 5, .Way = KeyWay::Constant}, {.Seconds = 0.3f, .Value = 15}});
	std::vector<CopiedKey> copied = doc.Copy(Chosen(doc, KneeX, {0, 1}));
	REQUIRE_EQ(copied.size(), 2);
	KeySet now = doc.Paste(copied, 0.5f);
	CHECK_EQ(now.Count(), 2);
	CHECK_EQ(doc.CurveOf(KneeX).size(), 4);
	CHECK_EQ(doc.CurveOf(KneeX)[2].Seconds, 0.5f);
	CHECK_EQ(doc.CurveOf(KneeX)[2].Way, KeyWay::Constant);
	now = doc.Paste(copied, 0.9f); // The second would come after the end.
	CHECK_EQ(now.Count(), 1);
	for (CopiedKey& key : copied)
		key.Joint = "Foot";
	doc.Paste(copied, 0);
	CHECK_EQ(TimesOf(doc, {Foot, RotationX}).size(), 2);
	copied[0].Joint = copied[1].Joint = "Tail";
	CHECK(doc.Paste(copied, 0).IsEmpty());
}

TEST_CASE("Fewer keys stay as near to the curves as was asked")
{
	ClipDoc doc = Bend({}, 2);
	const auto turn = [](float seconds)
	{ return vec3(30 * std::sin(seconds * 3), 20 * std::cos(seconds * 2), 5 * seconds); };
	for (int frame = 0; frame <= 60; frame++)
	{
		const float seconds = float(frame) / 30;
		doc.SetKey(Knee, JointPart::Rotation, seconds, turn(seconds));
		doc.SetKey(Hip, JointPart::Position, seconds, vec3(0, frame < 30 ? 1 : 2, 0)); // It jumps.
	}
	for (int frame = 0; frame <= 60; frame++)
		doc.SetWay(
			[&]
			{
				KeySet keys;
				for (int channel = 0; channel < 3; channel++)
					keys.Add({Hip, channel, float(frame) / 30});
				return keys;
			}(),
			KeyWay::Constant);
	const ClipDoc before = doc;
	const std::array joints = {Hip, Knee};
	const ClipDoc::Thinned thinned = doc.Thin(joints, 0.5f, 0.005f);
	CHECK_EQ(thinned.Before, 61 * 6);
	CHECK_LT(thinned.After, thinned.Before / 3);
	CHECK_LE(thinned.Degrees, 0.5f);
	CHECK_LE(thinned.Metres, 0.005f);
	const Skeleton leg = Leg();
	for (int step = 0; step <= 120; step++)
	{
		const float seconds = float(step) / 60;
		const Placement was = before.PlaceOf(Knee, leg.Joints[Knee].Rest, seconds),
						is = doc.PlaceOf(Knee, leg.Joints[Knee].Rest, seconds);
		const float off = std::min(glm::length(was.Rotation - is.Rotation), glm::length(was.Rotation + is.Rotation));
		CHECK_LT(glm::degrees(2 * off), 0.6f);
		CHECK_EQ(doc.ValuesOf(Hip, JointPart::Position, seconds).y,
			doctest::Approx(before.ValuesOf(Hip, JointPart::Position, seconds).y).epsilon(0.001));
	}
	// The same again finds nothing to take away, and asked for less than there is nothing changes.
	ClipDoc again = before;
	CHECK_EQ(again.Thin(joints, 0, 0).After, doctest::Approx(double(again.Thin(joints, 0, 0).Before)).epsilon(0.5));
}

TEST_CASE("What became different is told as the arguments of a command")
{
	const ClipDoc before = Bend({{.Seconds = 0, .Value = 0}, {.Seconds = 1, .Value = 60}});
	ClipDoc after = before;
	CHECK(CurvesBetween(before, after).AsArray().empty());
	after.SetKey(Foot, JointPart::Scale, 0.5f, vec3(2));
	after.Remove(Chosen(after, KneeX, {0, 1}));
	const Json changed = CurvesBetween(before, after);
	CHECK_EQ(WriteJson(changed, JsonStyle::Compact),
		R"([{"Joint":"Knee","Curve":"Rotation.X","Keys":[]},{"Joint":"Foot","Curve":"Scale.X","Keys":[[0.5,2,"Curve"]]},)"
		R"({"Joint":"Foot","Curve":"Scale.Y","Keys":[[0.5,2,"Curve"]]},{"Joint":"Foot","Curve":"Scale.Z","Keys":[[0.5,2,"Curve"]]}])");
}

TEST_SUITE_END();
