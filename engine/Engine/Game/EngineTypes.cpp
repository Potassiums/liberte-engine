#include "Engine/Game/EngineTypes.h"

#include "Engine/Animation/AnimationPlayer.h"
#include "Engine/Animation/SpriteAnimator.h"
#include "Engine/Audio/AudioComponents.h"
#include "Engine/Interface/InterfaceComponents.h"
#include "Engine/Modelling/ModellingComponents.h"
#include "Engine/Particles/ParticleSource.h"
#include "Engine/Physics/PhysicsComponents.h"
#include "Engine/Render/Components.h"
#include "Engine/Render/SpriteComponents.h"
#include "Engine/Script/Script.h"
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
	Add<ParticleSource>(components);
	Add<SoundListener>(components);
	Add<Canvas>(components);
	Add<CanvasFolder>(components);
	Add<Box>(components);
	Add<Stack>(components);
	Add<Picture>(components);
	Add<Label>(components);
	Add<Button>(components);
	AddScriptComponents(components);
}

std::vector<System> MakeEngineSystems()
{
	System clock{"Clock", "", [](StepContext& context) { MoveClocks(context.Content, context.Seconds); }};
	// Before all that moves something, so that what scripts decide is seen in the same step.
	System fixedUpdate{"FixedUpdate", "", [](StepContext& context) { context.Scripts.StepBefore(context.Step); }};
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
	// Everything is where it is now, and what touched is known.
	System update{"Update", "", [](StepContext& context) { context.Scripts.StepAfter(context.Step); }};
	// Only their clocks: the renderer moves them. After the scripts, so that what they begin is seen at once.
	System particles{
		"Particles", "", [](StepContext& context) { StepParticles(context.Content, context.Assets, context.Seconds); }};
	// The last: everything is where it is heard from now.
	System sound{"Sound", "", [](StepContext& context) { context.Audio.Step(); }};
	// Behind a Pause Menu the scripts of that menu are still called, and what is heard already plays on.
	fixedUpdate.GoesOnInPause = update.GoesOnInPause = sound.GoesOnInPause = true;
	return {clock, fixedUpdate, animation, sprites, physics, update, particles, sound};
}

} // namespace Engine
