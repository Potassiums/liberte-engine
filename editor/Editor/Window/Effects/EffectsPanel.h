#pragma once
// The page VFX: an effect of particles as it plays, its emitters side by side, and the values of whatever is chosen
// among them. docs/PARTICLES.md tells how it is used. It shows the effect that was clicked in the Content Browser, or
// the one that the selected source plays.
//
// Its parts are in files of their own: EffectsPanel.cpp has the frame, the header, the keys and what is done;
// EffectPreview.cpp the picture with the strip of time below it; EffectCards.cpp the emitters with their modules;
// EffectSide.cpp the values. The picture itself is the business of EffectPictures.
#include "Editor/Window/AssetField.h"
#include "Editor/Window/Effects/EffectPictures.h"
#include "Editor/Window/Panel.h"
#include "Editor/Window/PropertyRows.h"
#include "Engine/Particles/EmitterStarters.h"
#include "Engine/Particles/ParticleModules.h"

namespace Engine::Editor::Ui
{

class EffectsPanel final : public Panel
{
public:
	explicit EffectsPanel(Workspace& workspace)
		: m_Workspace(workspace)
	{
	}
	void Draw(Workspace& workspace) override;
	void DrawPictures(nvrhi::ICommandList* commands) { m_Pictures.Draw(m_Workspace, commands); }

private:
	enum class Part : uint8_t
	{
		Effect, // All of it: what belongs to no emitter.
		Emitter,
		Start,  // A module of its first list,
		Update, // or of its second.
		Look,
	};
	struct Choice
	{
		Part What = Part::Effect;
		size_t Emitter = 0;
		size_t Module = 0;
		bool operator==(const Choice&) const = default;
	};
	struct ListText // Of the two lists of an emitter's modules.
	{
		const char* Field; // Of the emitter: "Start".
		const char* Title;
		const char* Note;
	};
	static const ListText& TextOfList(Part list);
	static bool IsModule(Part part) { return part == Part::Start || part == Part::Update; }
	static bool Fits(const ParticleModuleInfo& info, Part list)
	{
		return list == Part::Start ? info.IsForStart : info.IsForUpdate;
	}
	static const std::vector<ParticleModule>& ListOf(const ParticleEmitter& emitter, Part list)
	{
		return list == Part::Start ? emitter.Start : emitter.Update;
	}
	static std::vector<ParticleModule>& ListOf(ParticleEmitter& emitter, Part list)
	{
		return list == Part::Start ? emitter.Start : emitter.Update;
	}

	enum class Menu : uint8_t
	{
		None,
		NewEffect,
		AddEmitter,
		AddModule, // Into the list m_AddTo.
		Emitter,   // What can be done to what is chosen.
		Module,
		Ground,
	};
	struct Pull // A bar in the strip of time that is moved, or made longer at its end.
	{
		size_t Emitter = 0;
		bool IsEnd = false;
		float Before = 0; // Its Delay or its Duration.
		float At = 0;     // Where the mouse took hold of it.
	};

	// --- EffectsPanel.cpp ---
	void Follow(); // To what was selected, unless it is pinned.
	AssetId Clicked() const;
	EntityId SourceWithout() const; // The selected source, if it plays nothing yet. Null: there is none.
	void TurnTo(AssetId effect);
	void Load();
	void KeepChoice(); // What is chosen is the same thing, wherever it is now.
	void DrawHeader();
	void DrawSubject(float left, float right, float y);
	void DrawUnreadable();
	void Open(Menu menu, ImVec2 at);
	void DrawPopups();
	void DrawEmitterMenu();
	void DrawModuleMenu();
	void DrawModuleKinds();
	void UseKeys();
	void Walk(int cards, int rows);

	bool CanEdit() const;
	bool CanAdd() const; // Emitters. Where no effect is open the page is empty, and the first one makes the file.
	const ParticleEmitter& ChosenEmitter() const { return m_Effect->Emitters[m_Chosen.Emitter]; }
	const ParticleModule* ChosenModule() const;
	void Choose(Choice choice);
	void ChooseShown(Choice choice); // And brings its card into sight.
	// These change the effect after everything is drawn, by the paths of its fields. `isDone`: false in the middle of a
	// drag.
	void Set(Json values, bool isDone = true);
	// If one of the Parameters gets another name with these values: what is taken from it along with them.
	Json WithRenamed(Json values) const;
	void SetEmitters(
		const std::function<void(std::vector<ParticleEmitter>& all)>& change, std::optional<Choice> then = {});
	// Opens it, and gives it to the source that waits for one. Null: it could not be made, and was said.
	AssetId MakeEffect(const std::string& name, const std::vector<ParticleEmitter>& emitters);
	bool GiveTo(EntityId source, AssetId effect);
	void NewEffect(EmitterStart start);
	// The page is empty, be it that there is no effect or that the first step of the one that was begun was undone.
	bool IsBlank() const;
	void BeginEffect(const std::string& name, ParticleEmitter emitter); // On an empty page, all in one step.
	void AddEmitter(EmitterStart start);
	void AddModule(Choice list, ParticleModule module); // Behind the one that `list` says.
	// Along a list, into the other one or to another emitter.
	void MoveModule(const Choice& from, Choice to, bool isCopy);
	void MoveEmitter(size_t from, size_t to, bool isCopy);
	void MoveChosen(int by);
	void Duplicate();
	void Remove();
	void Copy();
	bool CanPaste() const;
	void Paste();
	void Switch(const Choice& which); // On or off.
	void Rename(size_t emitter);

	// --- EffectPreview.cpp ---
	void DrawPreview(ImVec2 size);
	void DrawPicture(ImVec2 low, ImVec2 high);
	void DrawTime(ImVec2 low, ImVec2 high);
	void DrawBar(size_t emitter, ImVec2 low, ImVec2 high, bool isTall);
	void PullBar(size_t emitter, float left, float width);
	double StretchOfTime() const; // How much of it the strip shows.

	// --- EffectCards.cpp ---
	void DrawCards(ImVec2 size);
	void DrawCard(size_t index, ImVec2 size);
	void DrawCardHead(size_t index, float width);
	void DrawNameField(size_t index, float width);
	void DrawList(size_t emitter, Part list);
	void DrawModule(size_t emitter, Part list, size_t index);
	void DrawLook(size_t emitter);
	// A row of a card. True: it was clicked.
	bool DrawRow(const std::string& key, const Choice& choice, std::string_view title, std::string_view remark,
		std::string_view note, bool isOff, float reservedAtRight);
	void AcceptModule(size_t emitter, Part list, ImVec2 low, float rows);
	void AcceptEmitter(ImVec2 low, ImVec2 high, float left);
	float HeightOfCard(const ParticleEmitter& emitter) const;

	// --- EffectSide.cpp ---
	void DrawSide(ImVec2 size);
	void DrawCrumbs(float width);
	void DrawValues();

	Workspace& m_Workspace;
	AssetId m_Asset;
	AssetId m_Begun; // The last one whose file was made of an empty page.
	AssetId m_LastClicked;
	bool m_IsPinned = false;
	std::shared_ptr<const ParticleEffect> m_Effect; // As it is drawn now.
	std::string m_Problem;                          // Why it cannot be read.
	std::vector<float> m_Tails;                     // How long the last particles of each emitter live, in seconds.
	PropertyRows m_Rows;
	AssetField m_Field;

	Choice m_Chosen;
	// Of what is chosen, to find it again when something was put before it or taken away.
	std::string m_ChosenName;
	ParticleModuleKind m_ChosenKind = ParticleModuleKind::Count;
	size_t m_Count = 0;
	bool m_HasToShow = false; // Its card may be out of sight.

	std::string m_NewName;
	std::optional<size_t> m_Renamed;
	bool m_StartsName = false;
	int m_NamePictures = 0;

	Menu m_ToOpen = Menu::None;
	ImVec2 m_MenuAt{};
	Choice m_AddTo;

	EffectPictures m_Pictures;
	EffectPictures::Look m_Look;
	double m_Seconds = 0;
	double m_Speed = 1;
	bool m_IsHeld = false;
	std::optional<Pull> m_Pull;
	double m_Stretch = 1; // As it was when something in the strip was taken hold of.
};

std::string NameOf(EmitterStart start);
Icon IconOf(EmitterStart start);

} // namespace Engine::Editor::Ui
