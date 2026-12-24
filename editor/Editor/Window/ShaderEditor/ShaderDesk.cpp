#include "Editor/Window/ShaderEditor/ShaderDesk.h"

#include "Engine/Assets/BuiltIn.h"
#include "Engine/Assets/Material.h"
#include "Engine/Assets/Mesh.h"
#include "Engine/Core/File.h"
#include "Engine/Modelling/ModellingComponents.h"
#include "Engine/Reflect/Value.h"
#include "Engine/Render/Components.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <map>

namespace Engine::Editor::Ui
{

namespace
{

using Commands = std::vector<std::pair<const char*, Json>>;

// Only what is different, so that whoever else changes the same node at the same time is not undone by it.
Json ChangesOf(const ShaderNode& before, const ShaderNode& after)
{
	const Json was = ToJson(before), is = ToJson(after);
	Json changes = Json::MakeObject();
	for (const Json::Member& field : is.AsObject())
	{
		const Json* old = was.Find(field.Name);
		if (old && *old == field.Value)
			continue;
		if (field.Name != "Values" || !old)
		{
			changes.Set(field.Name, field.Value);
			continue;
		}
		Json values = Json::MakeObject();
		for (const Json::Member& value : field.Value.AsObject())
			if (const Json* one = old->Find(value.Name); !one || !(*one == value.Value))
				values.Set(value.Name, value.Value);
		changes.Set("Values", std::move(values));
	}
	return changes;
}

Commands CommandsBetween(const ShaderGraph& before, const ShaderGraph& after, AssetId shader)
{
	Commands out;
	const auto add = [&](const char* command, const char* what, Json list)
	{
		if (!list.AsArray().empty())
			out.push_back({command, Json::MakeObject({{"Shader", shader.ToText()}, {what, std::move(list)}})});
	};
	const auto has = [](const ShaderGraph& graph, const ShaderWire& wire)
	{ return std::ranges::find(graph.Wires, wire) != graph.Wires.end(); };

	Json removed = Json::MakeArray(), added = Json::MakeArray(), changed = Json::MakeArray(), loose = Json::MakeArray(),
		 wires = Json::MakeArray();
	for (const ShaderNode& node : before.Nodes)
		if (!after.Find(node.Id))
			removed.Append(node.Id);
	for (const ShaderNode& node : after.Nodes)
	{
		const ShaderNode* old = before.Find(node.Id);
		if (!old)
			added.Append(ToJson(node));
		else if (Json changes = ChangesOf(*old, node); !changes.AsObject().empty())
		{
			changes.Set("Id", node.Id);
			changed.Append(std::move(changes));
		}
	}
	for (const ShaderWire& wire : after.Wires)
		if (!has(before, wire))
			wires.Append(ToJson(wire));
	// First of all those that are gone, so that none that is new seems to close a circle with them. A wire that comes
	// in place of another needs nothing of the kind.
	for (const ShaderWire& wire : before.Wires)
		if (!has(after, wire) && after.Find(wire.From) && after.Find(wire.To) &&
			(wires.AsArray().size() != 1 || !after.WireInto(wire.To, wire.Input)))
			loose.Append(Json::MakeArray({wire.To, wire.Input}));
	add("Shader.Disconnect", "Inputs", std::move(loose));
	add("Shader.Remove", "Nodes", std::move(removed));
	add("Shader.Add", "Nodes", std::move(added));
	add("Shader.Set", "Nodes", std::move(changed));
	add("Shader.Connect", "Wires", std::move(wires));
	return out;
}

const AssetId s_DefaultMaterial = PartId(s_BuiltInFile, Material::s_AssetKind, "Default");

} // namespace

// --- what is shown ---

ShaderDesk::Subject ShaderDesk::Clicked()
{
	AssetDatabase& assets = m_Workspace.Edited.Assets();
	if (m_Workspace.IsAssetInDetails && !m_Workspace.SelectedAssets.empty())
	{
		const AssetEntry* entry = assets.Find(m_Workspace.SelectedAssets.back());
		if (entry && entry->Kind == Material::s_AssetKind)
			return {.Materials = {entry->Id}};
		if (entry && entry->Kind == ShaderGraph::s_AssetKind)
			return {.Shader = entry->Id};
		return {};
	}
	const std::vector<EntityId> selected = m_Workspace.Selected();
	if (selected.empty())
		return {};
	const World& world = m_Workspace.Edited.Shown();
	const Entity entity = world.Find(selected.back()); // A game that is played may have deleted it.
	const MeshRenderer* renderer = entity != Entity::None ? world.TryGet<MeshRenderer>(entity) : nullptr;
	const EditableMesh* made = renderer ? world.TryGet<EditableMesh>(entity) : nullptr;
	const Mesh* mesh =
		renderer ? m_ClickedMesh.Turn(assets, renderer->Mesh, made ? made->Content : Shared<EditMesh>()) : nullptr;
	if (!mesh)
		return {};
	Subject subject{.Object = selected.back()};
	for (size_t i = 0; i < mesh->Parts.size(); i++)
	{
		const AssetId own = i < renderer->Materials.size() ? renderer->Materials[i] : AssetId();
		const AssetId material = own ? own : mesh->Parts[i].Material;
		subject.Materials.push_back(material ? material : s_DefaultMaterial);
	}
	return subject;
}

void ShaderDesk::Follow()
{
	const AssetDatabase& assets = m_Workspace.Edited.Assets();
	if ((m_Material && !assets.Find(m_Material)) || (!m_Material && m_Shader && !assets.Find(m_Shader)))
	{
		m_Materials.clear();
		TurnTo({});
		IsPinned = false;
	}
	const AssetId asset = m_Workspace.IsAssetInDetails && !m_Workspace.SelectedAssets.empty()
							  ? m_Workspace.SelectedAssets.back()
							  : AssetId();
	const std::vector<EntityId> selected = m_Workspace.Selected();
	const EntityId object = asset || selected.empty() ? EntityId() : selected.back();
	const bool isNew = asset != m_LastAsset || object != m_LastObject;
	if (!IsPinned && (isNew || object))
	{
		m_LastAsset = asset;
		m_LastObject = object;
		// What has no material at all changes nothing here: one looks at a light and goes on with the nodes.
		if (Subject subject = Clicked(); subject.Shader && isNew)
		{
			m_Materials.clear();
			m_Object = {};
			TurnTo({});
			m_Shader = subject.Shader;
		}
		else if (!subject.Materials.empty())
		{
			m_Materials = std::move(subject.Materials);
			m_Object = subject.Object;
			if (isNew || std::ranges::find(m_Materials, m_Material) == m_Materials.end())
				TurnTo(
					std::ranges::find(m_Materials, m_Material) == m_Materials.end() ? m_Materials.front() : m_Material);
		}
	}
	Load();
}

void ShaderDesk::TurnTo(AssetId material)
{
	if (material == m_Material && material)
		return;
	m_Material = material;
	m_Shader = {};
	m_Loaded = nullptr;
	m_IsDragging = false;
	Load();
}

void ShaderDesk::Load()
{
	AssetDatabase& assets = m_Workspace.Edited.Assets();
	if (m_Material)
	{
		const auto material = assets.Load<Engine::Material>(m_Material);
		m_ShownMaterial = material ? *material : nullptr;
		m_Shader = m_ShownMaterial ? m_ShownMaterial->Shader : AssetId();
	}
	const auto graph =
		m_Shader ? assets.Load<ShaderGraph>(m_Shader) : Result<std::shared_ptr<const ShaderGraph>>(nullptr);
	if (!graph || !*graph)
	{
		if (m_Loaded)
			m_Revision++;
		m_Loaded = nullptr;
		Graph = ShaderGraph();
		return;
	}
	if (*graph == m_Loaded)
		return;
	m_Revision++;
	m_IsDragging = false;
	Take(*graph);
}

void ShaderDesk::Take(std::shared_ptr<const ShaderGraph> graph)
{
	m_Loaded = std::move(graph);
	Graph = *m_Loaded;
	View& view = Now();
	const auto height = [&](const ShaderNode& node)
	{ return std::ranges::find(view.Order, node.Id) - view.Order.begin(); }; // New ones on top.
	std::ranges::stable_sort(Graph.Nodes, {}, height);
	view.Order.clear();
	for (const ShaderNode& node : Graph.Nodes)
		view.Order.push_back(node.Id);
	std::erase_if(view.Picked, [&](uint32_t id) { return !Graph.Find(id); });
	if (!Graph.Find(view.Active))
		view.Active = view.Picked.empty() ? 0 : view.Picked.back();
}

std::string ShaderDesk::NameOf(AssetId asset) const
{
	const AssetEntry* entry = m_Workspace.Edited.Assets().Find(asset);
	return entry ? entry->Name : "Missing";
}

std::string ShaderDesk::FreePath(const std::string& folder, const std::string& name, const char* ending) const
{
	const std::string begin = folder.empty() ? name : folder + "/" + name;
	for (int number = 1;; number++)
	{
		const std::string path = begin + (number > 1 ? std::format(" {}", number) : "") + ending;
		std::error_code code;
		if (!std::filesystem::exists(m_Workspace.Edited.ProjectFolder() / PathFromUtf8(path), code))
			return path;
	}
}

void ShaderDesk::UseNodes()
{
	const AssetDatabase& assets = m_Workspace.Edited.Assets();
	const AssetEntry* entry = assets.Find(m_Material);
	if (!entry)
		return;
	const std::string name = entry->Name;
	const bool isOwn = assets.EditableTypeOf(m_Material) != nullptr;
	if (!isOwn && !m_Object)
	{
		m_Workspace.Say(
			std::format("{} cannot be changed, because it is no file of its own. Select an entity that has it, "
						"and it gets a copy",
				name),
			LogLevel::Warning);
		return;
	}
	const std::string path = entry->Path;
	const std::string folder = isOwn && path.find('/') != std::string::npos ? path.substr(0, path.rfind('/'))
							   : isOwn                                      ? ""
																			: "Materials";
	const auto make = [&](const char* command, const char* ending) -> AssetId
	{
		const std::optional<Json> made = m_Workspace.Run(
			command, Json::MakeObject({{"Path", FreePath(folder, name, ending)}, {"From", m_Material.ToText()}}));
		return made ? FromJson<AssetId>(*made->Find("Asset"), "Asset").Take() : AssetId();
	};
	const AssetId material = isOwn ? m_Material : make("Asset.Create", ".material");
	const AssetId shader = material ? make("Shader.Create", ".shader") : AssetId();
	if (!shader)
		return;

	Session& session = m_Workspace.Edited;
	session.BeginGroup("Use nodes");
	bool isGood = m_Workspace
					  .Run("Asset.Set", Json::MakeObject({{"Asset", material.ToText()},
											{"Values", Json::MakeObject({{"Shader", shader.ToText()}})}}))
					  .has_value();
	if (isGood && !isOwn)
	{
		const World& world = session.Scene();
		std::vector<AssetId> slots = world.TryGet<MeshRenderer>(world.Find(m_Object))->Materials;
		const size_t slot = static_cast<size_t>(std::ranges::find(m_Materials, m_Material) - m_Materials.begin());
		slots.resize(std::max(slots.size(), slot + 1));
		slots[slot] = material;
		isGood = m_Workspace
					 .Run("Component.Set", Json::MakeObject({{"Entities", Json::MakeArray({m_Object.ToText()})},
											   {"Component", "MeshRenderer"},
											   {"Values", Json::MakeObject({{"Materials", ToJson(slots)}})}}))
					 .has_value();
	}
	static_cast<void>(isGood ? session.EndGroup() : session.CancelGroup());
	if (isGood && !isOwn)
	{
		std::ranges::replace(m_Materials, m_Material, material);
		TurnTo(material);
	}
	Load();
}

// --- which nodes are meant ---

void ShaderDesk::Pick(uint32_t node, bool isMore)
{
	View& view = Now();
	const auto at = std::ranges::find(view.Picked, node);
	if (isMore && at != view.Picked.end())
	{
		view.Picked.erase(at);
		if (view.Active == node)
			view.Active = view.Picked.empty() ? 0 : view.Picked.back();
		return;
	}
	if (!isMore)
		view.Picked.clear();
	if (node)
		view.Picked.push_back(node);
	view.Active = node;
}

void ShaderDesk::PickAll()
{
	View& view = Now();
	view.Picked.clear();
	for (const ShaderNode& node : Graph.Nodes)
		view.Picked.push_back(node.Id);
	if (!Graph.Find(view.Active))
		view.Active = view.Picked.back();
}

void ShaderDesk::PickOthers()
{
	std::vector<uint32_t> others;
	for (const ShaderNode& node : Graph.Nodes)
		if (!IsPicked(node.Id))
			others.push_back(node.Id);
	Now().Active = others.empty() ? 0 : others.back();
	Now().Picked = std::move(others);
}

void ShaderDesk::PickAlong(bool isForward)
{
	std::vector<uint32_t>& picked = Now().Picked;
	for (size_t i = 0; i < picked.size(); i++)
		for (const ShaderWire& wire : Graph.Wires)
			if ((isForward ? wire.From : wire.To) == picked[i])
				if (const uint32_t other = isForward ? wire.To : wire.From; !IsPicked(other))
					picked.push_back(other);
}

void ShaderDesk::Raise(uint32_t node)
{
	if (const auto at = std::ranges::find(Graph.Nodes, node, &ShaderNode::Id); at != Graph.Nodes.end())
		std::rotate(at, at + 1, Graph.Nodes.end());
	std::vector<uint32_t>& order = Now().Order;
	if (const auto at = std::ranges::find(order, node); at != order.end())
		std::rotate(at, at + 1, order.end());
}

const ShaderSocket& ShaderDesk::SocketOf(const NodeEnd& end) const
{
	const ShaderNodeInfo& info = InfoOf(Graph.Find(end.Node)->Kind);
	return (end.IsOutput ? info.Outputs : info.Inputs)[*end.Socket];
}

bool ShaderDesk::CanPickedBeCopied() const
{
	const auto view = m_Views.find(m_Shader);
	return view != m_Views.end() && std::ranges::any_of(view->second.Picked,
										[&](uint32_t id)
										{
											const ShaderNode* node = Graph.Find(id);
											return node && node->Kind != ShaderNodeKind::Output;
										});
}

const ShaderNode* ShaderDesk::LeadOf(bool ShaderNode::* flag) const
{
	const auto view = m_Views.find(m_Shader);
	if (view == m_Views.end())
		return nullptr;
	// The Output can only be folded.
	const auto has = [&](const ShaderNode* node)
	{ return node && (node->Kind != ShaderNodeKind::Output || flag == &ShaderNode::IsFolded); };
	if (const ShaderNode* active = Graph.Find(view->second.Active); has(active))
		return active;
	for (const uint32_t id : view->second.Picked)
		if (const ShaderNode* node = Graph.Find(id); has(node))
			return node;
	return nullptr;
}

bool ShaderDesk::IsOn(bool ShaderNode::* flag) const
{
	const ShaderNode* lead = LeadOf(flag);
	return lead && lead->*flag;
}

// --- what is done to them ---

uint32_t ShaderDesk::Add(ShaderNodeKind kind, vec2 position, const NodeEnd& end, AssetId image)
{
	ShaderNode node = MakeShaderNode(kind, position);
	node.Id = Graph.FreeId();
	node.Image = image;
	const uint32_t id = node.Id;
	const ShaderNodeInfo& info = InfoOf(kind);
	Graph.Nodes.push_back(std::move(node));
	if (end && Graph.Find(end.Node)) // The end of its wire comes to where that was let go.
	{
		const std::vector<ShaderSocket>& sockets = end.IsOutput ? info.Inputs : info.Outputs;
		if (const std::optional<size_t> at = FittingSocket(sockets, SocketOf(end).Sort))
		{
			ShaderNode& made = *Graph.Find(id);
			const NodeShape shape = ShapeOf(Graph, made);
			made.Position.y -= end.IsOutput ? shape.YOfInput(*at) : shape.YOfOutput(*at);
			if (!end.IsOutput)
				made.Position.x -= shape.Size.x;
			const NodeEnd own{id, at, !end.IsOutput};
			const NodeEnd &from = end.IsOutput ? end : own, &to = end.IsOutput ? own : end;
			static_cast<void>(Graph.Connect({from.Node, SocketOf(from).Name, to.Node, SocketOf(to).Name}));
		}
	}
	Graph.Find(id)->Position = glm::round(Graph.Find(id)->Position);
	Pick(id);
	return id;
}

void ShaderDesk::DuplicatePicked()
{
	std::map<uint32_t, uint32_t> copies;
	View& view = Now();
	uint32_t active = 0;
	for (const uint32_t id : std::vector(view.Picked))
	{
		const ShaderNode* node = Graph.Find(id);
		if (!node || node->Kind == ShaderNodeKind::Output)
			continue;
		ShaderNode copy = *node;
		copy.Id = Graph.FreeId();
		copies[id] = copy.Id;
		if (id == view.Active)
			active = copy.Id;
		Graph.Nodes.push_back(std::move(copy));
	}
	if (copies.empty())
		return;
	for (const ShaderWire& wire : std::vector(Graph.Wires)) // What came in comes into the copy too.
		if (const auto to = copies.find(wire.To); to != copies.end())
		{
			const auto from = copies.find(wire.From);
			Graph.Wires.push_back(
				{from == copies.end() ? wire.From : from->second, wire.Output, to->second, wire.Input});
		}
	view.Picked.clear();
	for (const auto& [old, copy] : copies)
		view.Picked.push_back(copy);
	view.Active = active ? active : view.Picked.back();
}

void ShaderDesk::RemovePicked(bool joinsWires)
{
	const size_t before = Graph.Nodes.size();
	Graph.Remove(std::vector(Now().Picked), joinsWires);
	const size_t count = before - Graph.Nodes.size();
	if (count > 0)
		Commit(count == 1 ? "Delete node" : "Delete nodes");
}

void ShaderDesk::CopyPicked() const
{
	ShaderGraph copied; // With the Output, which is not pasted: so it is a whole shader, that can be checked.
	copied.Nodes = {Graph.Output()};
	const View& view = m_Views.at(m_Shader);
	for (const uint32_t id : view.Picked)
		if (const ShaderNode* node = Graph.Find(id); node && node->Kind != ShaderNodeKind::Output)
			copied.Nodes.push_back(*node);
	for (const ShaderWire& wire : Graph.Wires)
		if (copied.Find(wire.From) && copied.Find(wire.To))
			copied.Wires.push_back(wire);
	if (copied.Nodes.size() > 1)
		ImGui::SetClipboardText(WriteJson(ToJson(copied)).c_str());
}

bool ShaderDesk::CanPaste() const
{
	const char* text = ImGui::GetClipboardText();
	return text && *text == '{' && std::string_view(text).find("\"Nodes\"") != std::string_view::npos;
}

void ShaderDesk::Paste(vec2 position)
{
	const char* text = ImGui::GetClipboardText();
	const Result<Json> json = ReadJson(text ? text : "");
	Result<ShaderGraph> read = json ? FromJson<ShaderGraph>(*json, "The clipboard") : Error{"no nodes"};
	if (read)
		std::erase_if(read->Nodes, [](const ShaderNode& node) { return node.Kind == ShaderNodeKind::Output; });
	if (!read || read->Nodes.empty())
	{
		m_Workspace.Say("There are no nodes in the clipboard", LogLevel::Warning);
		return;
	}
	vec2 low(std::numeric_limits<float>::max());
	uint32_t next = Graph.FreeId();
	for (const ShaderNode& node : read->Nodes)
		low = glm::min(low, node.Position);
	std::map<uint32_t, uint32_t> now;
	View& view = Now();
	view.Picked.clear();
	for (ShaderNode node : read->Nodes)
	{
		now[node.Id] = next;
		node.Id = next++;
		node.Position = glm::round(node.Position - low + position);
		view.Picked.push_back(node.Id);
		Graph.Nodes.push_back(std::move(node));
	}
	view.Active = view.Picked.back();
	for (const ShaderWire& wire : read->Wires)
		if (now.contains(wire.From) && now.contains(wire.To))
			Graph.Wires.push_back({now[wire.From], wire.Output, now[wire.To], wire.Input});
	Commit(read->Nodes.size() == 1 ? "Paste node" : "Paste nodes");
}

void ShaderDesk::Turn(const char* verb, bool ShaderNode::* flag)
{
	const bool to = !IsOn(flag);
	size_t count = 0;
	for (const uint32_t id : Now().Picked)
		if (ShaderNode* node = Graph.Find(id);
			node && (node->Kind != ShaderNodeKind::Output || flag == &ShaderNode::IsFolded) && node->*flag != to)
		{
			node->*flag = to;
			count++;
		}
	if (count > 0)
		Commit(std::format("{} {}", verb, count == 1 ? "node" : "nodes"));
}

void ShaderDesk::PutBetween(uint32_t id, const ShaderWire& wire)
{
	constexpr float Gap = 40;
	ShaderNode& node = *Graph.Find(id);
	const ShaderNodeInfo& info = InfoOf(node.Kind);
	const ShaderNode &from = *Graph.Find(wire.From), &to = *Graph.Find(wire.To);
	const ShaderNodeInfo &source = InfoOf(from.Kind), &goal = InfoOf(to.Kind);
	const auto in = FittingSocket(info.Inputs, source.Outputs[*source.FindOutput(wire.Output)].Sort);
	const auto out = FittingSocket(info.Outputs, goal.Inputs[*goal.FindInput(wire.Input)].Sort);
	if (!in || !out)
		return;
	static_cast<void>(Graph.Connect({wire.From, wire.Output, id, info.Inputs[*in].Name}));
	static_cast<void>(Graph.Connect({id, info.Outputs[*out].Name, wire.To, wire.Input}));

	node.Position.x = std::max(node.Position.x, from.Position.x + ShapeOf(Graph, from).Size.x + Gap);
	const float by = std::ceil(node.Position.x + ShapeOf(Graph, node).Size.x + Gap - to.Position.x);
	if (by <= 0)
		return;
	std::vector<uint32_t> after{wire.To}; // And all that comes of it.
	for (size_t i = 0; i < after.size(); i++)
		for (const ShaderWire& other : Graph.Wires)
			if (other.From == after[i] && std::ranges::find(after, other.To) == after.end())
				after.push_back(other.To);
	for (const uint32_t one : after)
		Graph.Find(one)->Position.x += by;
}

bool ShaderDesk::Connect(const NodeEnd& output, const NodeEnd& input, const std::optional<ShaderWire>& instead)
{
	if (instead)
		Graph.Disconnect(instead->To, instead->Input);
	const ShaderSocket& socket = SocketOf(input);
	if (!Graph.Connect({output.Node, SocketOf(output).Name, input.Node, socket.Name}))
	{
		TakeBack();
		m_Workspace.Say("That wire would go round in a circle", LogLevel::Warning);
		return false;
	}
	return Commit(std::format("Connect {}: {}", TitleOf(*Graph.Find(input.Node)), socket.Title));
}

void ShaderDesk::TakeBack()
{
	if (m_Loaded)
		Take(m_Loaded);
}

bool ShaderDesk::Commit(const std::string& label, bool isDone)
{
	if (!m_Loaded)
		return false;
	Session& session = m_Workspace.Edited;
	const Commands commands = CommandsBetween(*m_Loaded, Graph, m_Shader);
	const bool isDrag = !isDone || m_IsDragging;
	m_IsDragging = !isDone;
	bool isGood = true;
	if (isDrag && commands.size() == 1)
		isGood =
			m_Workspace.Run(commands[0].first, commands[0].second, {.MergeKey = m_Workspace.DragKey()}).has_value();
	else if (!commands.empty())
	{
		session.BeginGroup(label);
		for (const auto& [command, arguments] : commands)
			if (isGood)
				isGood = m_Workspace.Run(command, arguments).has_value();
		static_cast<void>(isGood ? session.EndGroup() : session.CancelGroup());
	}
	if (isDone)
		m_Workspace.EndDrag();
	if (const auto now = session.Assets().Load<ShaderGraph>(m_Shader))
		Take(*now);
	return isGood;
}

} // namespace Engine::Editor::Ui
