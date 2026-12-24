#include "Engine/Game/EngineTypes.h"

#include "Engine/Animation/AnimationPlayer.h"
#include "Engine/Animation/SpriteAnimator.h"
#include "Engine/Audio/AudioComponents.h"
#include "Engine/Modelling/ModellingComponents.h"
#include "Engine/Physics/PhysicsComponents.h"
#include "Engine/Render/Components.h"
#include "Engine/Render/SpriteComponents.h"
#include "Engine/Sky/Atmosphere.h"
#include "Engine/World/Transform.h"
#include "Engine/World/World.h"

namespace Engine
{

template <class T>
static void Add(ComponentRegistry& components)
{
	[[maybe_unused]] const bool isAdded = components.Add<T>().IsOk();
	assert(isAdded);
}

void AddEngineComponents(ComponentRegistry& components)
{
	Add<Transform>(components);
	AddRenderComponents(components);
	AddModellingComponents(components);
	Add<Atmosphere>(components);
	AddAnimationComponents(components);
	AddSpriteAnimator(components);
	Add<Collider>(components);
	Add<Body>(components);
	Add<Character>(components);
	Add<Joint>(components);
	Add<PhysicsRules>(components);
	Add<SoundSource>(components);
	Add<SoundListener>(components);
}

std::vector<System> MakeEngineSystems()
{
	System clock{"Clock", "", [](StepContext& context) { MoveClocks(context.Content, context.Seconds); }};
	// Each game makes its own player in its first step: what is copied from here has none yet.
	System animation{"Animation", "", [player = std::shared_ptr<AnimationPlayer>()](StepContext& context) mutable
		{
			if (!player)
				player = std::make_shared<AnimationPlayer>(context.Assets);
			player->Advance(context.Content, context.Seconds, context.Step);
		}};
	System sprites{"Sprites", "", [player = std::shared_ptr<SpritePlayer>()](StepContext& context) mutable
		{
			if (!player)
				player = std::make_shared<SpritePlayer>(context.Assets);
			player->Advance(context.Content, context.Seconds);
		}};
	// After all that moves something: what the others have set in this step has its effect at once.
	System physics{"Physics", "", [](StepContext& context) { context.Physics.Step(context.Seconds); }};
	// The last: everything is where it is heard from now.
	System sound{"Sound", "", [](StepContext& context) { context.Audio.Step(); }};
	return {clock, animation, sprites, physics, sound}; // Scripts come with milestone 5.
}

} // namespace Engine
