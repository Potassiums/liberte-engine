#include "Engine/Animation/Animator.h"

#include "Engine/Animation/Animation.h"
#include "Engine/World/ComponentRegistry.h"

#include <algorithm>
#include <cassert>

namespace Engine
{

void Describe(StructBuilder<MotionClip>& type)
{
	type.Name("MotionClip");
	type.Field("Clip", &MotionClip::Clip, {.AssetKind = Animation::s_AssetKind});
	type.Field("At", &MotionClip::At, {.Note = "Where the motion's Blend has to be for this clip alone to be played"});
}

void Describe(StructBuilder<Motion>& type)
{
	type.Name("Motion");
	type.Field("Name", &Motion::Name, {.Note = "What Playing calls it"});
	type.Field("Clips", &Motion::Clips,
		{.Note = "One, or several to go between, such as walking At 1.5 and running At 5. They are kept in step, so "
				 "each has to be one round of the same movement"});
	type.Field("Blend", &Motion::Blend,
		{.Note = "Between which of the clips it is, by their At values: a speed, for example. Meant to be changed "
				 "while the game is played"});
	type.Field("Speed", &Motion::Speed, {.Note = "1: as fast as its clips", .Min = 0});
	type.Field("Loops", &Motion::Loops);
	type.Field("Next", &Motion::Next,
		{.Note = "The motion that follows when one that doesn't loop has ended. Empty: it stays as it ended"});
}

void Describe(StructBuilder<Animator>& type)
{
	type.Name("Animator").Note("Moves the joints of a skeleton. The meshes below it that are bound to joints follow");
	type.Field("Skeleton", &Animator::Skeleton, {.AssetKind = Skeleton::s_AssetKind});
	type.Field("Motions", &Animator::Motions, {.Note = "What it can do"});
	type.Field("Playing", &Animator::Playing,
		{.Note =
				"The name of the motion it is in. Naming another fades it in. Empty: it stands as its skeleton rests"});
	type.Field("FadeSeconds", &Animator::FadeSeconds,
		{.Note = "How long it takes from one motion to the next", .Unit = "s", .Min = 0});
	type.Field("Speed", &Animator::Speed, {.Note = "Of everything it does. 0 holds it", .Min = 0});
	type.Field("Start", &Animator::Start,
		{.Note = "How far into the first motion it begins, so that not all of a crowd move alike. Before the game is "
				 "played it stands like that",
			.Unit = "s",
			.Min = 0});
}

const Motion* Animator::Find(std::string_view name) const
{
	const auto found = std::ranges::find(Motions, name, &Motion::Name);
	return found == Motions.end() || name.empty() ? nullptr : &*found;
}

void Animator::Play(std::string_view name)
{
	Playing = name;
	if (!Tracks.empty())
		Tracks.push_back({Playing, 0, 0});
}

void Describe(StructBuilder<JointAttachment>& type)
{
	type.Name("JointAttachment")
		.Note("Keeps the entity where a joint is, of the nearest Animator above it. That sets its Transform");
	type.Field("Joint", &JointAttachment::Joint, {.Note = "Its name in the skeleton"});
}

void AddAnimationComponents(ComponentRegistry& components)
{
	[[maybe_unused]] const bool isAdded = components.Add<Animator>().IsOk() && components.Add<JointAttachment>().IsOk();
	assert(isAdded);
}

} // namespace Engine
