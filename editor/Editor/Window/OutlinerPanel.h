#pragma once
// The entities of the scene as a tree: to find them, select them, hide them, name them and put one below another. There
// are two of them. The Outliner has what stands in the world, and the Interface page has one of its own for what is
// seen on the screen. Neither shows what the other one has.
#include "Editor/GameInterface/CanvasPaper.h"
#include "Editor/Window/Panel.h"

#include <functional>
#include <optional>

namespace Engine::Editor::Ui
{

class OutlinerPanel final : public Panel
{
public:
	struct Page // What the Interface page adds to the list that it has at its side.
	{
		std::function<bool(ImVec2)> OpenMenu; // For what is selected. False: it has none for that.
		std::function<void(ImVec2)> OpenNew;  // Of the button beside the search.
		std::function<void()> Frame;
	};
	OutlinerPanel() = default;
	explicit OutlinerPanel(Page page)
		: m_Page(std::move(page))
	{
	}

	void Update(Workspace& workspace) override;
	void Draw(Workspace& workspace) override;
	bool IsInUse() const { return m_IsInUse; } // The arrow keys go through it.

private:
	enum class Order : uint8_t
	{
		Scene, // As they are in the tree.
		Name,
		NameDown,
		Kind,
		KindDown,
	};
	struct Line
	{
		Entity At = Entity::None;
		EntityId Id;
		int Depth = 0;
		bool HasChildren = false;
		bool IsOpen = false;
		bool IsFound = true; // By the search; else it is only above one that is.
	};
	// What the lines were made of. Others mean that they have to be made anew.
	struct Stamp
	{
		const World* Shown = nullptr;
		uint64_t Revision = 0, State = 0;
		bool operator==(const Stamp&) const = default;
	};

	void Arrange(Workspace& workspace);
	bool Has(Entity entity) const { return m_Parts->Contains(entity) == m_Page.has_value(); } // It is one of its own.
	// On the page a Canvas lies in a folder or at the top, and everything else in a Canvas.
	bool CanLieIn(const World& world, Entity entity, Entity parent) const;
	bool IsOpen(const World& world, Entity entity, EntityId id) const;
	void SetOpen(const World& world, Entity entity, bool isOpen);
	void Pick(Workspace& workspace, size_t line); // By a click or a key.
	void ReadKeys(Workspace& workspace, float rowHeight, float roomHeight);
	void DrawHeads(Workspace& workspace, float left, float right, float split);
	void DrawLine(Workspace& workspace, size_t index, float left, float right, float split);
	void DrawEye(Workspace& workspace, const Line& line, ImVec2 at, float height, bool isSelected);
	void AcceptDrop(Workspace& workspace, const Line& line, ImVec2 low, ImVec2 high);
	void DrawMenu(Workspace& workspace);
	void DrawFoot(Workspace& workspace, float left, float right, float y, float height);
	void DrawNothing(Workspace& workspace);

	std::optional<Page> m_Page;
	std::optional<InterfaceParts> m_Parts; // Of the world that is shown.
	bool m_IsInUse = false;
	std::string m_Search;
	Order m_Order = Order::Scene;
	std::vector<Line> m_Lines;
	Stamp m_Stamp;
	bool m_IsOld = true;
	bool m_IsPrefab = false;               // What is open, in place of a scene.
	std::unordered_set<EntityId> m_Turned; // Those that are not open or closed as they would be by themselves.
	std::unordered_set<EntityId> m_Selected, m_PartlyHidden;
	std::vector<EntityId> m_LastSelected;
	EntityId m_Anchor, m_Cursor; // From where Shift selects, and where the arrow keys go on from.
	bool m_WantsToReveal = false;
	EntityId m_Renamed;
	std::string m_NewName;
	bool m_IsRenameNew = false;
	size_t m_Found = 0, m_All = 0;
	std::vector<std::function<void()>> m_Later; // What changes the scene, after it was drawn.
};

} // namespace Engine::Editor::Ui
