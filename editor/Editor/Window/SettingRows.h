#pragma once
// The settings of a tool, row by row: a name at the left, a field at the right, and an arrow back to the standard where
// it is something else. PropertyRows does that for whatever is described; here the code says in every picture which
// rows there are, because some of them only count with others.
#include "Editor/Window/AssetField.h"
#include "Editor/Window/Widgets.h"

#include <optional>
#include <unordered_set>

namespace Engine::Editor::Ui
{

struct RowLook
{
	double Low = -std::numeric_limits<double>::infinity();
	double High = std::numeric_limits<double>::infinity();
	std::optional<std::pair<double, double>> Typed = {}; // What may be typed, if that is more than a drag reaches.
	double Step = 0;                                     // Of a drag, for each point. 0: 0.05, or 1 of whole ones.
	bool HasBar = false;
	const char* Unit = "";
	const char* Note = "";
	std::optional<double> Standard = {}; // None: there is no way back.
	bool IsEnabled = true;
};

struct RowChoice
{
	const char* Name = "";
	const char* Note = "";
};

struct RowButton
{
	const char* Name = "";
	Icon Look = Icon::None;
	const char* Keys = "";
	const char* Note = "";
	bool IsOn = false;
	bool IsEnabled = true;
};

// Words side by side in one body, each as wide as it needs to be. True: another one was chosen.
bool WordChoice(int& index, std::span<const RowChoice> choices, float width);

class SettingRows
{
public:
	void Begin(Workspace& workspace);
	void End(); // With the line between names and fields, which can be dragged.

	bool Section(const char* name); // False: it is folded, so its rows are left out.
	Edit Number(const char* name, double& value, const RowLook& look = {});
	Edit Whole(const char* name, int& value, const RowLook& look = {});
	bool Switch(const char* name, bool& isOn, const RowLook& look = {});
	// Up to three stand side by side where there is room for them. -1: none of them.
	bool Choice(const char* name, int& index, std::span<const RowChoice> choices, const RowLook& look = {});
	template <class T>
	bool Choice(const char* name, T& value, std::span<const RowChoice> choices, const RowLook& look = {})
	{
		int index = static_cast<int>(value);
		const bool isChanged = Choice(name, index, choices, look);
		value = static_cast<T>(index);
		return isChanged;
	}
	Edit Place(const char* name, dvec3& at, const RowLook& look = {});
	Edit Color(const char* name, vec3& color, const RowLook& look = {}); // Linear. The standard is a grey.
	// `none`: what it is called when there is none.
	bool Asset(const char* name, AssetId& asset, std::string_view kind, const char* none, const RowLook& look = {});
	void Reading(const char* name, std::string_view text, const RowLook& look = {});
	void Note(std::string_view text); // Over the whole width, in as many lines as it takes.
	int Buttons(std::span<const RowButton> buttons, int across = 2); // Returns which was pressed, -1 for none.

private:
	struct Frame // Of a row, while it is drawn.
	{
		ImVec2 At;
		float Left = 0, Split = 0, Right = 0, Height = 0;
		bool HasReset = false;
		float Width() const; // Of the field.
	};
	Frame BeginRow(const char* name, const RowLook& look, bool isChanged, int lines = 1);
	bool EndRow(const Frame& frame); // True: back to the standard.
	Edit DrawNumber(const char* name, double& value, const RowLook& look, bool isWhole);

	Workspace* m_Workspace = nullptr;
	std::unordered_set<std::string> m_Folded;
	AssetField m_Assets;
};

} // namespace Engine::Editor::Ui
