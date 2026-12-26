#pragma once
// What an asset is told by the entity that uses it, in Details: the parameters of an Animator's Animation Graph, and
// those of a ParticleSource's effect. There is a row for each that the asset has. Its value is the asset's own until
// the entity is given another one, and that alone is kept in the component's list of Parameters.
#include "Editor/Window/PropertyRows.h"

namespace Engine::Editor::Ui
{

class ParameterRows
{
public:
	virtual ~ParameterRows() = default;

	// Of entities that all have the component; the main one is the last. `component`: this one, and if it is one of a
	// copy of a prefab what is different there. Returns how many parameters are listed. With `isShown` false they are
	// only counted.
	size_t Draw(Workspace& workspace, const std::vector<EntityId>& entities, const PropertySource& component,
		PropertyRows& rows, const PropertyRows::Filter& filter, bool isShown = true);
	size_t CountChanged(Workspace& workspace, const PropertySource& component);

protected:
	struct Parameter // That the asset has.
	{
		std::string Name;
		const Type* What = nullptr; // float, bool, vec3, quat or vec4: a colour.
		vec4 Start{0.0f};
		std::string Note, Unit;
		double Min = -std::numeric_limits<double>::infinity();
		double Max = std::numeric_limits<double>::infinity();
	};
	struct Own // That the entity gives it.
	{
		std::string Name;
		vec4 Value{0.0f}; // Of a quat x, y, z and w.
	};
	struct Words
	{
		const char* Component; // Whose list of Parameters it is.
		const char* Id;        // Of the heading.
		const char* Note;
		const char* Its; // "its graph"
		const char* Several;
		const char* Unreadable;
	};

	virtual const Words& Say() const = 0;
	virtual AssetId AssetOf(const void* component) const = 0;
	virtual std::vector<Own> OwnOf(const void* component) const = 0;
	virtual Json ListOf(const std::vector<Own>& own) const = 0; // As the component keeps them.
	// Holds the asset, or it would be read again for every picture. None: it cannot be read.
	virtual std::optional<std::vector<Parameter>> Read(AssetDatabase& assets, AssetId asset) = 0;

private:
	class Form;

	// None: they have no asset, or not the same one, or it cannot be read.
	std::optional<std::vector<Parameter>> Find(Workspace& workspace, const PropertySource& component);
	void Set(Workspace& workspace, const std::vector<EntityId>& ids, const std::vector<Parameter>& parameters,
		const Json& values) const;
	void Write(Workspace& workspace, EntityId id, const std::vector<Own>& own) const;
	std::vector<Own> OwnOf(Workspace& workspace, EntityId id) const;
	bool DrawHead(const std::string& remark); // True: it is unfolded.
	void DrawUnknown(
		Workspace& workspace, const std::vector<EntityId>& ids, const std::string& name, PropertyRows& rows);

	bool m_IsFolded = false;
};

class AnimatorRows final : public ParameterRows
{
	const Words& Say() const override;
	AssetId AssetOf(const void* component) const override;
	std::vector<Own> OwnOf(const void* component) const override;
	Json ListOf(const std::vector<Own>& own) const override;
	std::optional<std::vector<Parameter>> Read(AssetDatabase& assets, AssetId asset) override;

	std::shared_ptr<const void> m_Graph;
};

class ParticleRows final : public ParameterRows
{
	const Words& Say() const override;
	AssetId AssetOf(const void* component) const override;
	std::vector<Own> OwnOf(const void* component) const override;
	Json ListOf(const std::vector<Own>& own) const override;
	std::optional<std::vector<Parameter>> Read(AssetDatabase& assets, AssetId asset) override;

	std::shared_ptr<const void> m_Effect;
};

} // namespace Engine::Editor::Ui
