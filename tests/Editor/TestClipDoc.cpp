// What the Timeline does to keys, without a window.
#include "Editor/Animation/ClipDoc.h"
#include "Editor/Animation/KeyMagnet.h"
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

TEST_CASE("Keys after the end of a clip that was made shorter stay where they are, whatever is done to the others")
{
	ClipDoc doc = Bend({{.Seconds = 0, .Value = 1}, {.Seconds = 0.5f, .Value = 10}, {.Seconds = 1, .Value = 3},
		{.Seconds = 1.5f, .Value = 4}, {.Seconds = 2, .Value = 5}});
	const KeySet all = Chosen(doc, KneeX, {0, 1, 2, 3, 4});
	const std::vector<float> times = {0, 0.5f, 1, 1.5f, 2};
	REQUIRE(doc.Mirror(all, {}, 0.0f));
	CHECK_EQ(TimesOf(doc, KneeX), times);
	CHECK_EQ(doc.CurveOf(KneeX)[4].Value, -5);
	doc.Scale(all, 0, 1, 0, 2);
	CHECK_EQ(TimesOf(doc, KneeX), times);
	doc.Move(all, [](const KeyRef&, float&, float& value) { value += 1; }, false);
	CHECK_EQ(TimesOf(doc, KneeX), times);
	doc.Move(all, [](const KeyRef&, float& seconds, float&) { seconds += 0.25f; }, false);
	CHECK_EQ(TimesOf(doc, KneeX), std::vector<float>{0.25f, 0.75f, 1, 1.5f, 2}); // None goes farther beyond it.
}

TEST_CASE("Turned round in time, keys go the same way back")
{
	ClipDoc doc = Bend({{.Seconds = 0.1f, .Value = 0, .Way = KeyWay::Cubic, .Ease = KeyEase::Out},
		{.Seconds = 0.4f, .Value = 10, .Way = KeyWay::Bounce}, {.Seconds = 0.5f, .Value = 20, .Way = KeyWay::Linear},
		{.Seconds = 0.8f, .Value = 5, .Way = KeyWay::Constant}});
	const ClipDoc before = doc;
	const KeySet all = Chosen(doc, KneeX, {0, 1, 2, 3});
	const auto turned = doc.Mirror(all, 0.45f, {});
	REQUIRE(turned);
	CHECK_EQ(turned->Count(), 4);
	for (const float at : {0.12f, 0.2f, 0.3f, 0.39f, 0.42f, 0.47f, 0.6f, 0.75f})
		CHECK_EQ(doc.ValuesOf(Knee, JointPart::Rotation, 0.9f - at).x,
			doctest::Approx(before.ValuesOf(Knee, JointPart::Rotation, at).x).epsilon(0.001));

	// Over a value, and nothing at all where there is no room.
	const auto low = doc.Mirror(*turned, {}, 0.0f);
	REQUIRE(low);
	CHECK_EQ(doc.CurveOf(KneeX)[0].Value, -5);
	CHECK_EQ(doc.CurveOf(KneeX)[0].Way, KeyWay::Linear);
	const Curve kept = doc.CurveOf(KneeX);
	CHECK_FALSE(doc.Mirror(*low, 0.2f, {}));
	CHECK_FALSE(doc.Mirror(*low, 0.9f, {}));
	CHECK_EQ(doc.CurveOf(KneeX), kept);
}

TEST_CASE("Easing is set for the chosen keys alone")
{
	ClipDoc doc = Bend({{.Seconds = 0, .Value = 0, .Way = KeyWay::Quartic}, {.Seconds = 0.5f, .Value = 10}});
	doc.SetEase(Chosen(doc, KneeX, {0}), KeyEase::Out);
	CHECK_EQ(doc.CurveOf(KneeX)[0].Ease, KeyEase::Out);
	CHECK_EQ(doc.CurveOf(KneeX)[1].Ease, KeyEase::Automatic);
	CHECK_GT(doc.ValuesOf(Knee, JointPart::Rotation, 0.1f).x, 5);
}

TEST_CASE("Handles of a key do not change the eased way of the one before it")
{
	ClipDoc doc = Bend({{.Seconds = 0, .Value = 0, .Way = KeyWay::Bounce}, {.Seconds = 0.5f, .Value = 10},
		{.Seconds = 1, .Value = 0}});
	doc.SetHandles(Chosen(doc, KneeX, {1}), HandleKind::Vector);
	CHECK_EQ(doc.CurveOf(KneeX)[0].Way, KeyWay::Bounce);
	CHECK_EQ(doc.CurveOf(KneeX)[1].Way, KeyWay::Curve);
	doc.SetHandles(Chosen(doc, KneeX, {0}), HandleKind::Vector); // Its own, whoever asks for that.
	CHECK_EQ(doc.CurveOf(KneeX)[0].Way, KeyWay::Curve);
}

TEST_CASE("A straight way has handles as well, and becomes a curve when one is pulled")
{
	const Curve keys = {{.Seconds = 0, .Value = 0}, {.Seconds = 0.3f, .Value = 30, .Way = KeyWay::Constant},
		{.Seconds = 0.6f, .Value = 0, .Way = KeyWay::Elastic}, {.Seconds = 0.9f, .Value = 0}};
	CHECK_FALSE(HandleOf(keys, 0, false));
	CHECK_FALSE(HandleOf(keys, 3, true));
	for (const size_t key : {1, 2}) // From one that stays, and from one that goes its own way.
	{
		CHECK_FALSE(HandleOf(keys, key, true));
		CHECK_FALSE(HandleOf(keys, key + 1, false));
	}
	const auto out = HandleOf(keys, 0, true), in = HandleOf(keys, 1, false);
	REQUIRE((out && in));
	CHECK(out->IsStraight);
	CHECK_EQ(out->To.x, doctest::Approx(0.1f));
	CHECK_EQ(out->To.y, doctest::Approx(10));
	CHECK_EQ(in->To.y, doctest::Approx(-10));

	ClipDoc doc = Bend(keys);
	doc.MoveHandle({Knee, RotationX, 0.3f}, false, vec2(-0.1f, 5), 1);
	const Curve& curve = doc.CurveOf(KneeX);
	CHECK_EQ(curve[0].Way, KeyWay::Curve);
	CHECK_EQ(curve[0].Out, HandleKind::Vector);
	CHECK_EQ(curve[1].In, HandleKind::Free);
	CHECK_EQ(curve[1].InValue, 5);
	CHECK_EQ(curve[1].Way, KeyWay::Constant);
	CHECK_FALSE(HandleOf(curve, 1, false)->IsStraight);
}

TEST_CASE("What is dragged stops at other keys")
{
	ClipDoc doc = Bend({{.Seconds = 0.1f, .Value = 0}, {.Seconds = 0.5f, .Value = 10}, {.Seconds = 0.9f, .Value = 3}});
	doc.SetKey(Hip, JointPart::Rotation, 0.52f, vec3(7, 0, 0));
	doc.SetKey(Hip, JointPart::Rotation, 0.8f, vec3(20, 0, 0));
	const ChannelRef hipX{Hip, RotationX};
	const ChannelRef seen[] = {KneeX, hipX};
	const KeySet dragged = Chosen(doc, KneeX, {1});
	const KeyMagnet magnet(doc, dragged, seen, false);

	// Along the frames: over the key of the other curve, never onto one of its own.
	const auto near8 = magnet.AlongTime(0.29f, 0.02f);
	REQUIRE(near8);
	CHECK_EQ(near8->By, doctest::Approx(0.01f));
	CHECK_EQ(near8->At, KeyRef{Hip, RotationX, 0.8f});
	CHECK_FALSE(magnet.AlongTime(0.29f, 0.005f));
	CHECK_FALSE(magnet.AlongTime(0.39f, 0.02f));
	CHECK_EQ(magnet.StandingAt(0.52f).size(), 1);
	CHECK(magnet.StandingAt(0.5f).empty()); // That is the one that goes.

	// Upwards: as high as its neighbours, and as what stands at the same time.
	const auto at = [](float by) { return [by](float seconds) { return seconds + by; }; };
	const auto high = magnet.AlongValues(at(0), -6.5f, 1);
	REQUIRE(high);
	CHECK_EQ(high->By, doctest::Approx(-0.5f));
	CHECK_EQ(high->At, KeyRef{Knee, RotationX, 0.9f});
	CHECK_FALSE(magnet.AlongValues(at(0), -3.2f, 1));            // The hip's 7 is not at this time,
	const auto beside = magnet.AlongValues(at(0.02f), -3.2f, 1); // but at that.
	REQUIRE(beside);
	CHECK_EQ(beside->At, KeyRef{Hip, RotationX, 0.52f});

	// A copy stops at what it was copied from: beside it, not on it.
	const KeyMagnet copies(doc, dragged, seen, true);
	CHECK_EQ(copies.StandingAt(0.5f).size(), 1);
	CHECK(copies.AlongValues(at(0.2f), 0.3f, 1));
}

TEST_CASE("A key is never pulled onto one of its own curve, whatever else stands there")
{
	ClipDoc doc = Bend({{.Seconds = 0.5f, .Value = 10}, {.Seconds = 0.7f, .Value = 3}});
	doc.SetKey(Hip, JointPart::Rotation, 0.5f, vec3(7, 0, 0));
	doc.SetKey(Hip, JointPart::Rotation, 0.7f, vec3(20, 0, 0));
	doc.SetKey(Foot, JointPart::Rotation, 0.5f, vec3(1, 0, 0));
	const ChannelRef hipX{Hip, RotationX}, footX{Foot, RotationX};
	const ChannelRef seen[] = {KneeX, hipX, footX};
	// Both have one there, as the three axes of a rotation always do.
	KeySet both = Chosen(doc, KneeX, {0});
	both.Add({Hip, RotationX, 0.5f});
	CHECK_FALSE(KeyMagnet(doc, both, seen, false).AlongTime(0.19f, 0.02f));
	// The foot has none there, but would take the knee's onto that one.
	both.Add({Foot, RotationX, 0.5f});
	CHECK_FALSE(KeyMagnet(doc, both, seen, false).AlongTime(0.19f, 0.02f));
	const KeySet foot = Chosen(doc, footX, {0});
	CHECK(KeyMagnet(doc, foot, seen, false).AlongTime(0.19f, 0.02f)); // Alone it may stand under them.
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
