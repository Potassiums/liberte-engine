#pragma once
// What the Details show of something that is seen on the screen of a game: where it lies, what it holds on to, how
// large it is, its row or column, its fill, its stroke, its effects and its text, in the order in which one designs.
// What is not in there follows below as rows, like everything of other components. docs/INTERFACE.md tells how it is
// used.
//
// InterfaceDetails.cpp has what is changed and where things lie, InterfaceStyle.cpp how they look, and
// InterfaceDetailsLinks.cpp what opens which Canvas.
#include "Editor/GameInterface/CanvasPaper.h"
#include "Editor/GameInterface/InterfaceMap.h"
#include "Editor/Window/AssetField.h"
#include "Editor/Window/Widgets.h"
#include "Editor/Window/Workspace.h"

#include <array>
#include <functional>
#include <optional>
#include <span>

namespace Engine::Editor::Ui
{

class InterfaceDetails
{
public:
	explicit InterfaceDetails(Workspace& workspace)
		: m_Workspace(workspace)
	{
	}

	// Notes whose keys it takes while something is typed or pulled here. In every picture.
	void Update();
	// Whether these are Boxes of an interface, or Canvases, or one folder. Of anything else there is no design.
	bool Knows(const std::vector<EntityId>& selected);
	void Draw(float width); // Of those.
	// The keys and the mouse on the Interface page, while nothing is selected there.
	static void DrawKeys(float width);
	// Those fields of a component that Draw has of what is selected. None: all of it is for the rows.
	std::span<const std::string_view> Drawn(std::string_view component) const;
	static std::span<const std::string_view> FieldsOf(std::string_view component); // Of whatever can be selected.

private:
	enum class Kind : uint8_t
	{
		Nothing,
		Boxes,
		Canvas,
		Folder,
	};
	struct Rows; // Fields below each other.
	struct FieldText
	{
		const char* Id;
		const char* Component;
		const char* Field; // Its path.
		const char* Hint;
	};
	struct Paint // A colour of what is selected, wherever it is kept.
	{
		const char* Name; // Of its fields.
		const char* Component;
		const char* Field;
		std::vector<EntityId> Ids;
		std::function<vec4(EntityId)> Of;
		bool ComesWithColor = false; // Nothing of it is seen until somebody chooses a colour, and then all of it.
	};
	struct Looks // Of one thing, before a number or a colour was pulled.
	{
		EntityId Id;
		std::array<std::optional<ComponentData>, 6> Components;
	};

	// --- InterfaceDetails.cpp ---
	const World& Scene() const { return m_Workspace.Edited.Shown(); }
	void Refresh(); // Where everything lies.
	void Do(const char* command, Json arguments);
	void Set(std::span<const EntityId> ids, const char* component, const char* field, Json value);
	void Set(std::span<const EntityId> ids, const char* component, Json values);
	// What changes in between with everything that can change along with it, so that Esc brings all of that back.
	void Hold(const Edit& edit, const std::function<void()>& change);
	std::vector<EntityId> Touched() const;
	void WrapText(Entity entity); // Whoever makes a text narrower wants it broken into lines.

	void DrawBoxes(Rows& rows);
	void DrawCanvas(Rows& rows);
	void DrawUse(Rows& rows); // What a Canvas is for.
	void DrawFolder(Rows& rows);
	void DrawAlign(Rows& rows);
	void DrawPlace(Rows& rows, bool isSize);
	void DrawPosition(Rows& rows);
	void DrawLayout(Rows& rows);
	void DrawAnchors(Rows& rows);
	// One number of several things. `set` gives all of them that.
	void NumberOfAll(std::span<const EntityId> ids, const char* id, float width, NumberLook look, std::string_view hint,
		const std::function<double(EntityId)>& valueOf, const std::function<void(float)>& set);
	template <class T, class Member> // `member`: what the number is in a T. It is shown so many `times` as large.
	void NumberOf(std::span<const EntityId> ids, float width, const FieldText& text, Member member, NumberLook look,
		double times = 1);
	template <class T, class Value>
	void ChoiceOf(std::span<const EntityId> ids, float width, const FieldText& text, Value T::* member,
		std::span<const std::string> names);
	template <class T>
	void CheckOf(Rows& rows, std::span<const EntityId> ids, const FieldText& text, bool T::* member, const char* words);

	// --- InterfaceDetailsLinks.cpp ---
	void DrawLinks(Rows& rows); // Of a Canvas,
	void DrawOpens(Rows& rows); // and of something on one.
	void ChangeLink(EntityId from, size_t index, const char* name, Json value);
	void RemoveLink(EntityId from, size_t index);

	// --- InterfaceStyle.cpp ---
	template <class T>
	Paint PaintOf(
		const char* name, const char* component, const char* field, vec4 T::* member, std::vector<EntityId> ids) const;
	void DrawStack(Rows& rows);
	void DrawAppearance(Rows& rows);
	void DrawFill(Rows& rows);
	void DrawGround(Rows& rows); // The fill of a Canvas.
	void DrawStroke(Rows& rows);
	void DrawEffects(Rows& rows);
	void DrawEffectsMenu();
	void DrawLetters(Rows& rows);
	void DrawPaint(Rows& rows, const Paint& paint); // Its swatch, its number and how much of it is seen.
	void DrawPictureFill(Rows& rows, std::span<const EntityId> ids);
	void GivePictures(Json fields);      // To those that have none.
	bool AreTexts() const;               // All that is selected. Then their colours are those of their letters.
	std::vector<EntityId> Texts() const; // With the words on what is selected.
	std::vector<EntityId> Pictures(const std::function<bool(const Picture&)>& isMeant = {}) const;
	float Units(float size) const; // On the Canvas that they lie on, of so many on one of the usual size.

	Workspace& m_Workspace;
	Kind m_Kind = Kind::Nothing;
	std::vector<EntityId> m_Ids;       // What is selected, the main one last.
	std::optional<InterfaceMap> m_Map; // At each Canvas's own size, whatever shape the page shows.
	std::vector<Looks> m_Before;
	AssetField m_TextureField, m_FontField;
	bool m_HasPageKeys = false; // They were the Interface page's before somebody came here,
	bool m_IsDone = false;      // and go back to it now.
};

} // namespace Engine::Editor::Ui
