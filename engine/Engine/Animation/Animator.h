#pragma once
// The components that move characters. What a character does is all in its Animator: whoever names another motion in
// Playing gets it faded in, be it a script, the editor or a file.
#include "Engine/Animation/GraphPlay.h"
#include "Engine/Core/Id.h"
#include "Engine/Core/Text.h"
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

struct AnimatorParameter // One of its graph's that is something else than the graph says.
{
	std::string Name; // Whatever the case.
	float Value = 0;  // Of a switch or a trigger 1 for on. Of a Vec3 or a Quat its X.
	float Y = 0, Z = 0;
	float W = 1; // Of a Quat. All the others leave it as it is, so that files do not have it.
	vec3 AsVec3() const { return {Value, Y, Z}; }
	vec4 AsVec4() const { return {Value, Y, Z, W}; }
	quat AsQuat() const; // Of the length 1, whatever is written there.
};
void Describe(StructBuilder<AnimatorParameter>& type);

// Does one of its Motions, or all that a Graph says. With a Graph its motions, Playing and FadeSeconds do not count.
struct Animator
{
	AssetId Skeleton;
	std::vector<Motion> Motions;
	std::string Playing;
	float FadeSeconds = 0.2f;
	float Speed = 1;
	float Start = 0;
	AssetId Graph;
	std::vector<AnimatorParameter> Parameters;

	// --- how it stands while a game is played; not saved ---
	std::vector<MotionTrack> Tracks; // The newest last. Empty: it has not begun.
	std::vector<MotionEvent> Events; // The latest ones, the newest last.
	GraphPlay InGraph;

	const Motion* Find(std::string_view name) const; // Null: there is none.
	// From its beginning, also when it is the one that is being played already.
	void Play(std::string_view name);
	// Of its graph. What is no parameter there does nothing, and the log says so.
	void Set(std::string_view parameter, vec4 value) // As the list keeps it.
	{
		for (AnimatorParameter& each : Parameters)
			if (IsSameName(each.Name, parameter))
			{
				each = {std::move(each.Name), value.x, value.y, value.z, value.w};
				return;
			}
		Parameters.push_back({std::string(parameter), value.x, value.y, value.z, value.w});
	}
	void Set(std::string_view parameter, vec3 value) { Set(parameter, vec4(value, 1)); }
	void Set(std::string_view parameter, quat value) { Set(parameter, vec4(value.x, value.y, value.z, value.w)); }
	void Set(std::string_view parameter, float value) { Set(parameter, vec3(value, 0, 0)); }
	void Set(std::string_view parameter, bool isOn) { Set(parameter, isOn ? 1.0f : 0.0f); }
	void Fire(std::string_view trigger) { Set(trigger, true); } // On for one step.
};
void Describe(StructBuilder<Animator>& type);

// Hangs an entity on a joint: a sword in a hand, a camera on a head.
struct JointAttachment
{
	std::string Joint;
	EntityId Target;           // The entity with the Animator. None: the nearest above it that has one.
	bool SkipRotation = false; // Only its position is the joint's.
};
void Describe(StructBuilder<JointAttachment>& type);

void AddAnimationComponents(ComponentRegistry& components);

} // namespace Engine
