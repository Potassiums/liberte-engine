#pragma once
// The components that move characters. What a character does is all in its Animator: whoever names another motion in
// Playing gets it faded in, be it a script, the editor or a file.
#include "Engine/Core/Id.h"
#include "Engine/Reflect/Type.h"

#include <string>
#include <string_view>
#include <vector>

namespace Engine
{

class ComponentRegistry;

struct MotionClip
{
	AssetId Clip;
	float At = 0;
};
void Describe(StructBuilder<MotionClip>& type);

// Something a character can do: a clip, or several between which it goes smoothly, as from walking to running.
struct Motion
{
	std::string Name;
	std::vector<MotionClip> Clips;
	float Blend = 0;
	float Speed = 1;
	bool Loops = true;
	std::string Next;
};
void Describe(StructBuilder<Motion>& type);

struct MotionTrack // A motion that is being played.
{
	std::string Name;
	float Phase = 0; // How far through it is, 0 to 1.
	float Faded = 1; // How far it has come in, 0 to 1.
};

struct MotionEvent // That a clip told.
{
	std::string Name;
	std::string Motion;
	uint64_t Step = 0; // Of the simulation.
};

struct Animator
{
	AssetId Skeleton;
	std::vector<Motion> Motions;
	std::string Playing;
	float FadeSeconds = 0.2f;
	float Speed = 1;
	float Start = 0;

	// --- how it stands while a game is played; not saved ---
	std::vector<MotionTrack> Tracks; // The newest last. Empty: it has not begun.
	std::vector<MotionEvent> Events; // The latest ones, the newest last.

	const Motion* Find(std::string_view name) const; // Null: there is none.
	// From its beginning, also when it is the one that is being played already.
	void Play(std::string_view name);
};
void Describe(StructBuilder<Animator>& type);

// Hangs an entity on a joint: a sword in a hand, a camera on a head.
struct JointAttachment
{
	std::string Joint;
};
void Describe(StructBuilder<JointAttachment>& type);

void AddAnimationComponents(ComponentRegistry& components);

} // namespace Engine
