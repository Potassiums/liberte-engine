#pragma once
// An effect of particles that was clicked in the Content Browser: how it looks while it plays, and its emitters with
// what is done to their particles, in the order in which it is done. docs/PARTICLES.md tells how it is used.
#include "Editor/Window/EffectPictures.h"
#include "Editor/Window/PropertyRows.h"
#include "Engine/Particles/ParticleModules.h"

#include <deque>
#include <set>

namespace Engine::Editor::Ui
{

class EffectPanel
{
public:
	void Draw(Workspace& workspace, const AssetEntry& entry, PropertyRows& rows);
	void DrawPictures(Workspace& workspace, nvrhi::ICommandList* commands) { m_Pictures.Draw(workspace, commands); }

private:
	struct Stack // One of the two lists of an emitter's modules.
	{
		const char* Field; // Of the emitter: "Start".
		const char* Title;
		const char* Note;
		const std::vector<ParticleModule>& List;
	};

	void DrawPreview(Workspace& workspace);
	void DrawAdding(Workspace& workspace);
	void DrawEmitter(Workspace& workspace, size_t index);
	void DrawEmitterMenu(Workspace& workspace, size_t index);
	void DrawStack(Workspace& workspace, size_t emitter, const Stack& stack);
	void DrawModule(Workspace& workspace, size_t emitter, const Stack& stack, size_t index);
	void DrawModuleMenu(Workspace& workspace, size_t emitter, const Stack& stack, size_t index);
	bool DrawHead(const std::string& key, const std::string& title, const char* note, const std::string& remark,
		float depth, float reservedAtRight, bool isFaint); // True: it is unfolded.

	// Changes the effect after everything is drawn, by these paths. `isDone`: false in the middle of a drag.
	void Set(Workspace& workspace, Json values, bool isDone = true);
	// If one of the Parameters gets another name with these values: what is taken from it along with them.
	Json WithRenamed(Json values) const;
	void SetEmitters(Workspace& workspace, const std::function<void(std::vector<ParticleEmitter>& all)>& change);
	void SetList(Workspace& workspace, size_t emitter, const Stack& stack,
		const std::function<void(std::vector<ParticleModule>& all)>& change);

	AssetId m_Asset;
	std::shared_ptr<const ParticleEffect> m_Effect; // As it is drawn now.
	PropertyRows* m_Rows = nullptr;
	std::deque<AnyValue> m_Values; // Of modules, while they are drawn.

	EffectPictures m_Pictures;
	EffectPictures::Look m_Look;
	double m_Seconds = 0;
	bool m_IsHeld = false;
	std::set<std::string> m_Folded;   // Emitters and lists,
	std::set<std::string> m_Unfolded; // and modules, which are folded at first.
	std::string m_ToShow;             // A module that was just added.
};

} // namespace Engine::Editor::Ui
