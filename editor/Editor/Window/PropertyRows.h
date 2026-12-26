#pragma once
// Rows with the names and values of a described struct, to look at and to change: of a component, on one or on many
// entities at once, or of an asset. What a row looks like follows from the type of its value alone.
#include "Editor/Window/AssetField.h"
#include "Editor/Window/Widgets.h"
#include "Editor/Window/Workspace.h"
#include "Engine/Reflect/Value.h"

#include <functional>
#include <map>
#include <span>
#include <unordered_map>

namespace Engine
{
struct ParticleEffect;
}

namespace Engine::Editor::Ui
{

struct PropertyChange
{
	std::optional<size_t> Thing;      // None: all of them.
	Json Values = Json::MakeObject(); // By the paths of the fields. Empty if only a drag has ended.
	bool IsDone = false;
};

// Of an entity in a copy of a prefab: what is marked and taken back is what is different from its original there.
struct PrefabFields
{
	std::vector<std::string> Own; // The paths of the fields that are.
	// "Prefab.Revert" or "Prefab.Apply" for the field at this path. Empty: for all of the component.
	std::function<void(const char* command, const std::string& path)> Run;

	bool Has(std::string_view path) const; // It, or something around it or in it.
};

// What a text can be, where it names something that is known.
struct TextChoices
{
	std::vector<std::string> Names;
	std::string WhyNone;    // Said in place of the list if there are none.
	std::string WhyMissing; // About a text that is not among them.
};

struct PropertySource
{
	std::string Name; // "Transform": what is unfolded or being dragged in it is kept apart from that of others by this.
	const Type* What = nullptr;
	std::vector<const void*> Values; // One for each of the things, the main one's last. Good while they are drawn.
	const void* Standard = nullptr;
	std::function<void(const PropertyChange& change)> Set;
	const PrefabFields* Copy = nullptr;    // Then Standard is what the prefab has.
	std::vector<std::string> Without = {}; // Fields that are drawn in another way, by somebody else.
	bool KeepsNames = false; // They are shown as they are written, because somebody has to write them the same.
	int Depth = 0;           // How far its rows are moved in.
	const ParticleEffect* Effect = nullptr;          // What it is a part of: values can be taken from its Parameters.
	std::map<std::string, TextChoices> Choices = {}; // By the paths of the fields that are chosen from a list.
};

// How a value of a particle module goes over the time: of a colour its band, of numbers their lines.
void DrawParticleCurve(ImDrawList* list, const Type& type, const void* value, ImVec2 low, ImVec2 high);

class PropertyRows
{
public:
	struct Filter
	{
		std::string Words;
		bool HasOnlyChanged = false;
	};

	// Returns how many of its fields are listed. With `isShown` false they are only counted.
	size_t Draw(Workspace& workspace, const PropertySource& source, const Filter& filter, bool isShown = true);
	// After all are drawn: only now what was done in them is carried out, because that may move what is drawn.
	void CarryOut();
	void Later(std::function<void()> run) { m_Later.push_back(std::move(run)); }

	static size_t CountChanged(const PropertySource& source);

private:
	struct Row
	{
		std::string Path; // "Keys[2].Time"
		std::string Name; // As it is shown.
		const Type* ValueType = nullptr;
		const Field* About = nullptr; // Its limits and its note; of an element of a list those of the list.
		std::vector<const void*> Values;
		const void* Standard = nullptr; // Null: it has none, as an element of a list.
		int Depth = 0;
		bool IsElement = false;
	};

	void DrawRow(const Row& row);
	void DrawValue(const Row& row, float width);
	void DrawNumbers(const Row& row, float width, int count);
	void DrawRotation(const Row& row, float width);
	void DrawTextChoice(const Row& row, const TextChoices& choices, float width);
	void DrawEntity(const Row& row, float width);
	void DrawAsset(const Row& row, float width);
	void DrawListHead(const Row& row, float width);
	void DrawRowMenu(const Row& row);
	// Of a ParticleNumber, ParticleVector or ParticleColor: how it comes about, and what it is as far as there is room.
	void DrawParticleValue(const Row& row, float width);
	void DrawParameterChoice(const Row& name, const std::vector<std::string>& choices, float width);

	void Hold(const Row& row);
	void Put(const Row& row, const std::string& path, Json value, const Edit& edit);
	void Replace(const Row& row, Json value)
	{
		Put(row, row.Path, std::move(value), {.IsChanged = true, .IsDone = true});
	}
	void TakeBack(const Row& row); // To the standard, or to what the prefab has.
	void EditList(const Row& list, const std::function<void(Json::Array&)>& edit); // Of each thing.
	static ptrdiff_t IndexOf(const Row& element);
	Row ListAround(const Row& element) const;
	static bool IsMixed(const Row& row);
	static bool BeginsOpen(const Row& row);
	bool IsOpen(const Row& row) const;
	void Unfold(const std::string& path, bool isOpen = true);
	bool IsChanged(const Row& row) const;

	// Only while something is drawn.
	Workspace* m_Workspace = nullptr;
	const PropertySource* m_Source = nullptr;
	Filter m_Filter;

	std::unordered_map<std::string, bool> m_Unfolded; // What somebody opened or closed.
	std::string m_HeldPath; // What is being dragged, and what it was in each of the things before.
	std::vector<Json> m_Held;
	std::unordered_map<std::string, std::vector<vec3>> m_Degrees; // The angles shown last: a rotation has many.
	std::string m_PickerWords;
	AssetField m_Assets;
	std::vector<std::function<void()>> m_Later;
};

} // namespace Engine::Editor::Ui
