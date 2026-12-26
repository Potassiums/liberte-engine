#include "Editor/Window/Animation/GraphDesk.h"

#include "Editor/Animation/GraphCopy.h"
#include "Engine/Animation/GraphNodes.h"
#include "Engine/Core/Text.h"
#include "Engine/Reflect/Value.h"

#include <algorithm>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

using Commands = std::vector<std::pair<const char*, Json>>;

// Only what is different, so that whoever else changes the same part at the same time is not undone by it.
template <class T>
Json ChangesOf(const T& before, const T& after)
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

struct Difference
{
	Json Removed = Json::MakeArray(), Nodes = Json::MakeArray(), States = Json::MakeArray(),
		 Transitions = Json::MakeArray(), Parameters = Json::MakeArray(), Changed = Json::MakeArray();

	template <class T, class Find>
	void Compare(const std::vector<T>& before, const std::vector<T>& after, const Find& find, Json& added)
	{
		for (const T& one : after)
		{
			const T* old = find(one.Id);
			if (!old)
				added.Append(ToJson(one));
			else if (Json changes = ChangesOf(*old, one); !changes.AsObject().empty())
			{
				changes.Set("Id", one.Id);
				Changed.Append(std::move(changes));
			}
		}
		for (const T& one : before)
			if (std::ranges::find(after, one.Id, &T::Id) == after.end())
				Removed.Append(one.Id);
	}
};

// Parameters are only added by this: whatever else is done to them has commands of its own.
Commands CommandsBetween(const AnimationGraph& before, const AnimationGraph& after, AssetId graph)
{
	Difference is;
	is.Compare(before.Nodes, after.Nodes, [&](uint32_t id) { return before.Find(id); }, is.Nodes);
	is.Compare(before.States, after.States, [&](uint32_t id) { return before.FindState(id); }, is.States);
	is.Compare(
		before.Transitions, after.Transitions, [&](uint32_t id) { return before.FindTransition(id); }, is.Transitions);
	for (const GraphParameter& parameter : after.Parameters)
		if (!before.FindParameter(parameter.Name))
			is.Parameters.Append(ToJson(parameter));
	Json removed = Json::MakeArray();
	for (const Json& id : is.Removed.AsArray()) // An Output goes with its state.
		if (const GraphNode* node = before.Find(static_cast<uint32_t>(id.AsInteger()));
			!node || node->Kind != GraphNodeKind::Output)
			removed.Append(id);

	const auto has = [](const AnimationGraph& all, const GraphWire& wire)
	{ return std::ranges::find(all.Wires, wire) != all.Wires.end(); };
	Json wires = Json::MakeArray(), loose = Json::MakeArray();
	for (const GraphWire& wire : after.Wires)
		if (!has(before, wire))
			wires.Append(ToJson(wire));
	// First of all those that are gone, so that none that is new seems to close a circle with them. A wire that comes
	// in place of another needs nothing of the kind.
	for (const GraphWire& wire : before.Wires)
		if (!has(after, wire) && after.Find(wire.From) && after.Find(wire.To) &&
			(wires.AsArray().size() != 1 || !after.WireInto(wire.To, wire.Input)))
			loose.Append(Json::MakeArray({wire.To, wire.Input}));

	Commands out;
	const auto add = [&](const char* command, std::initializer_list<std::pair<const char*, Json*>> lists)
	{
		Json arguments = Json::MakeObject({{"Graph", graph.ToText()}});
		bool isAny = false;
		for (const auto& [name, list] : lists)
			if (!list->AsArray().empty())
			{
				arguments.Set(name, std::move(*list));
				isAny = true;
			}
		if (isAny)
			out.push_back({command, std::move(arguments)});
	};
	add("AnimationGraph.Disconnect", {{"Inputs", &loose}});
	add("AnimationGraph.Remove", {{"Parts", &removed}});
	add("AnimationGraph.Add", {{"Parameters", &is.Parameters}, {"Nodes", &is.Nodes}, {"States", &is.States},
								  {"Transitions", &is.Transitions}});
	add("AnimationGraph.Set", {{"Parts", &is.Changed}});
	add("AnimationGraph.Connect", {{"Wires", &wires}});
	return out;
}

// Nothing but where nodes lie and which are folded: that is worth no file.
bool IsOnlyArranged(const AnimationGraph& before, AnimationGraph after)
{
	for (GraphNode& node : after.Nodes)
		if (const GraphNode* old = before.Find(node.Id))
		{
			node.Position = old->Position;
			node.IsFolded = old->IsFolded;
		}
	return CommandsBetween(before, after, {}).empty();
}

} // namespace

// --- which graph ---

void GraphDesk::Follow()
{
	m_Characters.Follow();
	const AssetDatabase& assets = m_Workspace.Edited.Assets();
	const AssetId asset = m_Workspace.IsAssetInDetails && !m_Workspace.SelectedAssets.empty()
							  ? m_Workspace.SelectedAssets.back()
							  : AssetId();
	if (asset != std::exchange(m_LastAsset, asset))
		if (const AssetEntry* entry = assets.Find(asset); entry && entry->Kind == AnimationGraph::s_AssetKind)
			Open(asset);
	const Animator* animator = m_Characters.AnimatorNow();
	const AssetId own = animator ? animator->Graph : AssetId();
	const EntityId object = m_Characters.Object();
	if (object != m_LastObject || own != m_LastOwn)
	{
		m_LastObject = object;
		m_LastOwn = own;
		// One that plays none changes nothing here: it can be given what is open.
		if (own && assets.Find(own))
			Open(own);
	}
	if (m_Id && !assets.Find(m_Id))
		Open({});
	// The empty page is for a character that plays nothing: what is begun there would come in the place of its graph.
	if (IsDraft() && own && assets.Find(own))
		Open(own);
	Load();
	TurnToWanted();
	Play();
}

std::string GraphDesk::Name() const
{
	const AssetEntry* entry = m_Workspace.Edited.Assets().Find(m_Id);
	return entry ? entry->Name : "Graph";
}

void GraphDesk::Open(AssetId graph)
{
	if (graph == m_Id)
		return;
	m_Id = graph;
	m_Loaded = nullptr;
	m_IsDragging = false;
	m_Order.clear();
	m_Sheet = m_Machine = 0;
	m_Wanted.reset();
	m_Own = {};
	m_NextMachine = MakeGraphNode(GraphNodeKind::StateMachine);
	if (!graph) // An empty page begins as it always does.
		std::erase_if(m_Views, [](const auto& view) { return !view.first.first; });
	Load();
	const World& world = m_Workspace.Edited.Shown();
	const Animator* animator = m_Characters.AnimatorNow();
	if (!graph || (animator && animator->Graph == graph))
		return;
	for (const World::OutlineEntry& entry : world.Outline()) // Whoever plays it is shown with it.
		if (const Animator* one = world.TryGet<Animator>(entry.At); one && one->Graph == graph)
		{
			m_LastObject = world.IdOf(entry.At);
			m_LastOwn = graph;
			m_Characters.TakeEntity(m_LastObject);
			return;
		}
	if (!m_Characters.SkeletonId())
		if (const std::vector<AnimationDesk::Listed> all = m_Characters.Characters(); !all.empty())
			all.front().Entity ? m_Characters.TakeEntity(all.front().Entity)
							   : m_Characters.TakeModel(all.front().Asset);
}

AssetId GraphDesk::MakeFile(bool isFromMotions)
{
	const std::string who = m_Characters.NameOfCharacter();
	Json arguments = Json::MakeObject(
		{{"Path", m_Characters.FreePath(who.empty() ? "Animation Graph" : who + " Graph", ".animationgraph")}});
	const EntityId object = m_Characters.Object();
	if (isFromMotions && object)
		arguments.Set("From", object.ToText());
	const std::optional<Json> made = m_Workspace.Run("AnimationGraph.Create", arguments);
	return made ? FromJson<AssetId>(*made->Find("Asset"), "Asset").Take() : AssetId();
}

void GraphDesk::Create(bool isFromMotions)
{
	const AssetId made = MakeFile(isFromMotions);
	if (!made)
		return;
	Open(made);
	if (CanBeGiven())
		GiveToCharacter();
}

bool GraphDesk::HasMotions() const
{
	const Animator* animator = m_Characters.AnimatorNow();
	return animator && !animator->Motions.empty();
}

bool GraphDesk::CanBeGiven() const
{
	const Animator* animator = m_Characters.AnimatorNow();
	return m_Id && animator && animator->Graph != m_Id && m_Workspace.IsEditing();
}

void GraphDesk::GiveToCharacter()
{
	const std::string label = std::format("Have {} play {}", m_Characters.NameOfCharacter(), Name());
	Session& session = m_Workspace.Edited;
	session.BeginGroup(label);
	const bool isGood =
		m_Workspace
			.Run("Component.Set",
				Json::MakeObject({{"Entities", Json::MakeArray({m_Characters.Object().ToText()})},
					{"Component", "Animator"}, {"Values", Json::MakeObject({{"Graph", m_Id.ToText()}})}}))
			.has_value();
	static_cast<void>(isGood ? session.EndGroup() : session.CancelGroup());
}

void GraphDesk::Load()
{
	if (IsDraft())
	{
		if (m_Loaded)
			return;
		m_Revision++;
		m_IsDragging = false;
		Take(std::make_shared<const AnimationGraph>());
		return;
	}
	const auto graph = m_Workspace.Edited.Assets().Load<AnimationGraph>(m_Id);
	if (!graph || !*graph)
	{
		if (m_Loaded)
			m_Revision++;
		m_Loaded = nullptr;
		Graph = AnimationGraph();
		m_Problems.clear();
		return;
	}
	if (*graph == m_Loaded)
		return;
	m_Revision++;
	m_IsDragging = false;
	Take(*graph);
}

void GraphDesk::Take(std::shared_ptr<const AnimationGraph> graph)
{
	m_Loaded = std::move(graph);
	m_IsStale = true;
	Graph = *m_Loaded;
	// With nothing but the Output nobody has begun yet, and that is no mistake.
	m_Problems = Graph.Nodes.size() > 1 ? ProblemsOf(Graph) : std::vector<GraphProblem>();
	std::ranges::stable_sort(Graph.Nodes, {}, [&](const GraphNode& node)
		{ return std::ranges::find(m_Order, node.Id) - m_Order.begin(); }); // New ones on top.
	m_Order.clear();
	for (const GraphNode& node : Graph.Nodes)
		m_Order.push_back(node.Id);
	const auto isGone = [&](uint32_t id)
	{
		return id != s_EntryId && id != s_AnyId && !Graph.Find(id) && !Graph.FindState(id) && !Graph.FindTransition(id);
	};
	for (auto& [key, view] : m_Views)
		if (key.first == m_Id)
			view.Forget(isGone);
	if (m_Sheet && !Graph.FindState(m_Sheet))
		m_Sheet = 0;
	if (!Graph.Find(m_Machine))
	{
		// The first one there is: one of the graph itself, if it has any.
		m_Machine = 0;
		for (const bool isAny : {false, true})
			for (const GraphNode& node : m_Loaded->Nodes)
				if (!m_Machine && node.Kind == GraphNodeKind::StateMachine && (isAny || node.State == 0))
					m_Machine = node.Id;
	}
}

const std::string* GraphDesk::ProblemOf(uint32_t id) const
{
	const auto found = std::ranges::find(m_Problems, id, &GraphProblem::Id);
	return found == m_Problems.end() ? nullptr : &found->Message;
}

// --- which part of it ---

void GraphDesk::OpenPart(uint32_t id)
{
	m_Wanted = id;
	m_IsWantedPicked = false;
	m_Workspace.StayAwake();
}

void GraphDesk::ShowPart(uint32_t id)
{
	m_Wanted = id;
	m_IsWantedPicked = true;
	m_Workspace.StayAwake();
}

void GraphDesk::TurnToWanted()
{
	if (!m_Wanted)
		return;
	const uint32_t id = *std::exchange(m_Wanted, {});
	const GraphNode* node = Graph.Find(id);
	const GraphState* state = Graph.FindState(id);
	const GraphTransition* transition = Graph.FindTransition(id);
	const bool isMachine = m_IsWantedPicked ? state || transition : node && node->Kind == GraphNodeKind::StateMachine;
	if (!node && !state && !transition && id != 0)
		return;
	if (isMachine)
		m_Machine = !m_IsWantedPicked ? id : state ? state->Machine : transition->Machine;
	else
		m_Sheet = !m_IsWantedPicked ? id : node ? node->State : 0;
	m_Workspace.Show(isMachine ? PanelId::StateMachine : PanelId::AnimationGraph);
	if (!m_IsWantedPicked)
		return;
	CanvasView& view = isMachine ? StatesView() : NodesView();
	view.Pick(id);
	view.WantsPicked = true;
}

std::vector<GraphDesk::PathStep> GraphDesk::PathTo(uint32_t id) const
{
	std::vector<PathStep> path;
	while (id && path.size() < 2 * size_t{AnimationGraph::s_Deepest} + 2)
	{
		if (const GraphNode* machine = Graph.Find(id))
		{
			path.push_back({id, true, TitleOf(*machine)});
			id = machine->State;
		}
		else if (const GraphState* state = Graph.FindState(id))
		{
			path.push_back({id, false, state->Name});
			id = state->Machine;
		}
		else
			break;
	}
	path.push_back({0, false, Name()});
	std::ranges::reverse(path);
	return path;
}

void GraphDesk::NeedMachine()
{
	if (m_Machine)
		return;
	const GraphNode output = *Graph.OutputOf(0);
	GraphNode node = m_NextMachine;
	node.Id = Graph.FreeId();
	node.Position = output.Position - vec2(300, 0);
	const uint32_t id = node.Id;
	Graph.Nodes.push_back(std::move(node));
	if (!Graph.WireInto(output.Id, "Pose"))
		static_cast<void>(Graph.Connect({id, output.Id, "Pose"}));
	m_Views[{m_Id, id}] = StatesView(); // It is seen as it was.
	m_Machine = id;
}

std::string GraphDesk::NameOfPart(uint32_t id) const
{
	if (const GraphState* state = Graph.FindState(id))
		return state->Name;
	if (const GraphTransition* transition = Graph.FindTransition(id))
		return std::format(
			"{} > {}", NameOfPart(transition->From ? transition->From : s_AnyId), NameOfPart(transition->To));
	if (const GraphNode* node = Graph.Find(id))
		return TitleOf(*node);
	return id == s_EntryId ? "Entry" : id == s_AnyId ? "Any state" : "";
}

// --- what is done to it ---

void GraphDesk::TakeBack()
{
	if (m_Loaded)
		Take(m_Loaded);
}

bool GraphDesk::Commit(const std::string& label, bool isDone)
{
	if (!m_Loaded)
		return false;
	if (IsDraft()) // Nothing in it can be dragged but what only lies elsewhere then, and that comes when it is done.
		return CommitDraft(label);
	Session& session = m_Workspace.Edited;
	const Commands commands = CommandsBetween(*m_Loaded, Graph, m_Id);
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
		if (isGood && IsBegunAnew())
			GiveToCharacter();
		static_cast<void>(isGood ? session.EndGroup() : session.CancelGroup());
	}
	if (isDone)
		m_Workspace.EndDrag();
	if (const auto now = session.Assets().Load<AnimationGraph>(m_Id))
		Take(*now);
	return isGood;
}

bool GraphDesk::CommitDraft(const std::string& label)
{
	if (IsOnlyArranged(*m_Loaded, Graph))
	{
		Take(std::make_shared<const AnimationGraph>(Graph));
		return true;
	}
	if (!CanBegin(m_Workspace, Graph, CheckAnimationGraph(Graph)))
	{
		TakeBack();
		return false;
	}
	Session& session = m_Workspace.Edited;
	session.BeginGroup(label);
	const AssetId made = MakeFile(false);
	bool isGood = bool(made);
	for (const auto& [command, arguments] : CommandsBetween(AnimationGraph(), Graph, made))
		if (isGood)
			isGood = m_Workspace.Run(command, arguments).has_value();
	if (!isGood)
	{
		static_cast<void>(session.CancelGroup());
		TakeBack();
		return false;
	}
	m_Id = m_Begun = made;
	for (auto view = m_Views.begin(); view != m_Views.end();) // Whoever has hold of one keeps it.
	{
		const auto each = view++;
		if (each->first.first)
			continue;
		auto moved = m_Views.extract(each);
		moved.key().first = made;
		m_Views.insert(std::move(moved));
	}
	const bool isGiven = CanBeGiven();
	if (isGiven)
		GiveToCharacter();
	static_cast<void>(session.EndGroup());
	if (const auto now = session.Assets().Load<AnimationGraph>(made))
		Take(*now);
	m_Workspace.Say(std::format("{} is a file of the project now{}", session.Assets().Find(made)->Path,
		isGiven ? std::format(", and {} plays it", m_Characters.NameOfCharacter()) : ""));
	return true;
}

bool GraphDesk::IsBegunAnew() const
{
	const Animator* animator = m_Characters.AnimatorNow();
	return m_Id == m_Begun && animator && !m_Workspace.Edited.Assets().Find(animator->Graph) &&
		   m_Loaded->Nodes.size() == 1 && m_Loaded->Parameters.empty() && !IsOnlyArranged(*m_Loaded, Graph);
}

void GraphDesk::Raise(uint32_t node)
{
	if (const auto at = std::ranges::find(Graph.Nodes, node, &GraphNode::Id); at != Graph.Nodes.end())
		std::rotate(at, at + 1, Graph.Nodes.end());
	if (const auto at = std::ranges::find(m_Order, node); at != m_Order.end())
		std::rotate(at, at + 1, m_Order.end());
}

std::vector<uint32_t> GraphDesk::Duplicate(const std::vector<uint32_t>& ids)
{
	const AnimationGraph parts = TakeParts(Graph, ids);
	const std::map<uint32_t, uint32_t> copies = PutParts(Graph, parts, m_Sheet, m_Machine, vec2(0));
	for (const GraphWire& wire : std::vector(Graph.Wires)) // What came in comes into the copy too.
		if (const auto to = copies.find(wire.To); to != copies.end() && !copies.contains(wire.From))
			Graph.Wires.push_back({wire.From, to->second, wire.Input});
	std::vector<uint32_t> made;
	for (const uint32_t id : ids)
		if (const auto copy = copies.find(id); copy != copies.end())
			made.push_back(copy->second);
	return made;
}

void GraphDesk::Copy(const std::vector<uint32_t>& ids) const
{
	if (const AnimationGraph parts = TakeParts(Graph, ids); HasNodes(parts) || HasStates(parts))
		ImGui::SetClipboardText(WriteParts(parts).c_str());
}

bool GraphDesk::CanPaste() const
{
	const char* text = ImGui::GetClipboardText();
	return text && HasParts(text);
}

std::vector<uint32_t> GraphDesk::Paste(vec2 at, bool isOfStates)
{
	const char* text = ImGui::GetClipboardText();
	const Result<AnimationGraph> parts = ReadParts(text ? text : "");
	const char* wrong = !parts                             ? parts.GetError().Message.c_str()
						: isOfStates && !HasStates(*parts) ? "There are no states in the clipboard"
						: !isOfStates && (HasStates(*parts) || !HasNodes(*parts)) ? "States go into a State Machine"
																				  : nullptr;
	if (wrong)
	{
		m_Workspace.Say(wrong, LogLevel::Warning);
		return {};
	}
	if (isOfStates)
		NeedMachine();
	const std::map<uint32_t, uint32_t> now = PutParts(Graph, *parts, m_Sheet, m_Machine, at - CornerOf(*parts));
	std::vector<uint32_t> made;
	for (const auto& [from, to] : now)
	{
		const GraphNode* node = isOfStates ? nullptr : parts->Find(from);
		const GraphState* state = isOfStates ? parts->FindState(from) : nullptr;
		if ((node && !parts->FindState(node->State)) || (state && !parts->Find(state->Machine)))
			made.push_back(to);
	}
	return made;
}

std::optional<size_t> GraphDesk::AddInput(uint32_t id)
{
	GraphNode& node = *Graph.Find(id);
	const size_t count = CountPoses(node);
	if (count >= AnimationGraph::s_MostPoints)
		return {};
	if (!InfoOf(node.Kind).HasPoints)
		node.Values.Set("Count", count + 1);
	else if (count < 2)
		node.Points.push_back(count == 0 ? vec2(0) : node.Points[0] + vec2(1, 0));
	else // As far on as from the one before.
		node.Points.push_back(
			node.Points[count - 1] +
			(node.Kind == GraphNodeKind::Blend1D ? node.Points[count - 1] - node.Points[count - 2] : vec2(1, 0)));
	return count;
}

bool GraphDesk::Connect(
	uint32_t from, const NodeEnd& input, const std::optional<GraphWire>& instead, const std::string& label)
{
	if (instead)
		Graph.Disconnect(instead->To, instead->Input);
	const std::vector<GraphSocket> inputs = InputsOf(*Graph.Find(input.Node));
	size_t socket = *input.Socket;
	if (socket >= inputs.size()) // Where one pose more would go.
	{
		const std::optional<size_t> added = AddInput(input.Node);
		if (!added)
			return false;
		socket = *added;
	}
	const GraphNode& node = *Graph.Find(input.Node);
	const GraphSocket goal = InputsOf(node)[socket];
	if (Graph.Leads(input.Node, from))
	{
		TakeBack();
		m_Workspace.Say("That wire would go round in a circle", LogLevel::Warning);
		return false;
	}
	if (!Graph.Connect({from, input.Node, goal.Name}))
	{
		TakeBack();
		m_Workspace.Say(goal.Sort == GraphSort::Pose   ? "A pose has to go in there"
						: goal.Sort == GraphSort::Vec3 ? "A Vec3 has to go in there"
						: goal.Sort == GraphSort::Quat ? "A Quat has to go in there"
													   : "A number has to go in there",
			LogLevel::Warning);
		return false;
	}
	return Commit(label.empty() ? std::format("Connect {}: {}", TitleOf(node), goal.Title) : label);
}

bool GraphDesk::RunForGraph(const char* command, const char* what, Json list, const RunOptions& options)
{
	const bool isGood =
		m_Workspace.Run(command, Json::MakeObject({{"Graph", m_Id.ToText()}, {what, std::move(list)}}), options)
			.has_value();
	if (const auto now = m_Workspace.Edited.Assets().Load<AnimationGraph>(m_Id))
		Take(*now);
	return isGood;
}

std::string GraphDesk::AddParameter(ParameterKind kind, const std::string& name)
{
	const GraphParameter made{.Name = Graph.FreeParameterName(name), .Kind = kind};
	Graph.Parameters.push_back(made);
	return Commit("Add " + made.Name) ? made.Name : "";
}

bool GraphDesk::SetParameter(const std::string& name, Json changes, const std::string& label, bool isDone)
{
	changes.Set("Name", name);
	Session& session = m_Workspace.Edited;
	const bool isDrag = !isDone || m_IsDragging;
	m_IsDragging = !isDone;
	if (!isDrag)
		session.BeginGroup(label);
	const bool isGood = RunForGraph("AnimationGraph.SetParameters", "Parameters", Json::MakeArray({std::move(changes)}),
		isDrag ? RunOptions{.MergeKey = m_Workspace.DragKey()} : RunOptions());
	if (!isDrag)
		static_cast<void>(isGood ? session.EndGroup() : session.CancelGroup());
	if (isDone)
		m_Workspace.EndDrag();
	return isGood;
}

void GraphDesk::RemoveParameter(const std::string& name)
{
	RunForGraph("AnimationGraph.Remove", "Parameters", Json::MakeArray({name}));
}

size_t GraphDesk::CountUses(std::string_view parameter) const
{
	return static_cast<size_t>(std::ranges::count_if(Graph.Nodes, [&](const GraphNode& node)
								   { return IsSameName(node.Parameter, parameter) || Uses(node.Code, parameter); }) +
							   std::ranges::count_if(Graph.Transitions,
								   [&](const GraphTransition& each) { return Uses(each.Condition, parameter); }));
}

// --- how it is played ---

const Animator* GraphDesk::FindInGame() const
{
	const Animator* animator = m_Workspace.IsPlaying() ? m_Characters.AnimatorNow() : nullptr;
	return animator && m_Id && animator->Graph == m_Id ? animator : nullptr;
}

void GraphDesk::Play()
{
	m_InGame = FindInGame();
	if (!m_Loaded)
	{
		m_Places.clear();
		return;
	}
	AnimationPlayer& player = m_Workspace.Edited.Animations();
	if (m_Own.Graph != m_Id || m_Own.Skeleton != m_Characters.SkeletonId())
	{
		m_Own.Graph = m_Id;
		m_Own.Skeleton = m_Characters.SkeletonId();
		if (const Animator* animator = m_Characters.AnimatorNow(); animator && animator->Graph == m_Id)
			m_Own.Parameters = animator->Parameters;
		m_IsStale = true;
	}
	if (const int picture = ImGui::GetFrameCount(); picture != std::exchange(m_PlayedAt, picture) && !m_InGame)
	{
		const float gone = m_IsRunning ? ImGui::GetIO().DeltaTime * Speed : 0;
		if (const float seconds = std::exchange(m_ToGo, 0.0f) + gone; seconds > 0 || m_IsStale)
			player.Advance(m_Own, seconds, ++m_Step);
		m_IsStale = false;
	}
	const World& world = m_Workspace.Edited.Shown();
	const Entity stands = world.Find(m_Characters.Object()); // Where in the world, for those that look at something.
	const mat4 place = stands == Entity::None ? mat4(1.0f) : WorldMatrix(world, stands, player);
	player.PlaceJoints(m_InGame ? *m_InGame : m_Own, m_Places, place);
	if ((m_IsRunning && !IsDraft()) || m_InGame) // Nothing moves in an empty one.
		m_Workspace.StayAwake();
}

void GraphDesk::StepOnce()
{
	m_IsRunning = false;
	m_ToGo = 1.0f / 60;
	m_Workspace.StayAwake();
}

void GraphDesk::Restart()
{
	const bool wasInScene = m_Characters.AnimatorNow() && m_Characters.AnimatorNow()->Graph == m_Id;
	m_Own.Parameters = wasInScene ? m_Characters.AnimatorNow()->Parameters : std::vector<AnimatorParameter>();
	m_Own.InGraph = {};
	m_IsStale = true;
}

void GraphDesk::Ask(uint32_t stateOrTransition)
{
	m_Own.InGraph.Asked = stateOrTransition;
	m_IsStale = true;
}

float GraphDesk::ValueOf(const GraphParameter& parameter) const
{
	const std::vector<AnimatorParameter>& all = m_InGame ? m_InGame->Parameters : m_Own.Parameters;
	const auto set =
		std::ranges::find_if(all, [&](const AnimatorParameter& each) { return IsSameName(each.Name, parameter.Name); });
	const float value = set == all.end() ? parameter.Start : set->Value;
	return parameter.HasLimits() ? std::clamp(value, parameter.Min, parameter.Max) : value;
}

vec3 GraphDesk::Vec3Of(const GraphParameter& parameter) const
{
	for (const AnimatorParameter& each : m_InGame ? m_InGame->Parameters : m_Own.Parameters)
		if (IsSameName(each.Name, parameter.Name))
			return each.AsVec3();
	return parameter.StartVec3;
}

void GraphDesk::SetVec3(const GraphParameter& parameter, vec3 value)
{
	m_Workspace.StayAwake();
	if (m_InGame)
	{
		m_Workspace.Run("Play.SetParameter", Json::MakeObject({{"Entity", m_Characters.Object().ToText()},
												 {"Name", parameter.Name}, {"Value", ToJson(value)}}));
		return;
	}
	m_Own.Set(parameter.Name, value);
	m_IsStale = true;
}

quat GraphDesk::QuatOf(const GraphParameter& parameter) const
{
	for (const AnimatorParameter& each : m_InGame ? m_InGame->Parameters : m_Own.Parameters)
		if (IsSameName(each.Name, parameter.Name))
			return each.AsQuat();
	return parameter.StartQuat;
}

void GraphDesk::SetQuat(const GraphParameter& parameter, quat value)
{
	m_Workspace.StayAwake();
	if (m_InGame)
	{
		m_Workspace.Run("Play.SetParameter", Json::MakeObject({{"Entity", m_Characters.Object().ToText()},
												 {"Name", parameter.Name}, {"Value", ToJson(value)}}));
		return;
	}
	m_Own.Set(parameter.Name, value);
	m_IsStale = true;
}

bool GraphDesk::WasFired(const std::string& trigger) const
{
	const auto fired = m_FiredAt.find(trigger);
	return fired != m_FiredAt.end() && ImGui::GetTime() - fired->second < 0.25;
}

void GraphDesk::SetValue(const GraphParameter& parameter, float value)
{
	if (parameter.Kind == ParameterKind::Trigger && value > 0)
		m_FiredAt[parameter.Name] = ImGui::GetTime();
	m_Workspace.StayAwake();
	if (m_InGame)
	{
		m_Workspace.Run("Play.SetParameter",
			Json::MakeObject({{"Entity", m_Characters.Object().ToText()}, {"Name", parameter.Name}, {"Value", value}}));
		return;
	}
	m_Own.Set(parameter.Name, value);
	m_IsStale = true;
}

Result<float> GraphDesk::Work(const std::string& formula, std::optional<float> seconds) const
{
	const std::vector<FormulaName> names = FormulaNamesOf(Graph, seconds.has_value());
	const Result<Formula> read = Formula::Read(formula, names);
	if (!read)
		return read.GetError();
	if (seconds && read->Gives() != FormulaSort::Switch)
		return Error{"A condition is on or off, and this is a number. Compare it, as in Speed > 1"};
	std::vector<float> values;
	for (const GraphParameter& parameter : Graph.Parameters)
		values.push_back(ValueOf(parameter));
	if (seconds)
		values.push_back(*seconds);
	return read->Run(values);
}

// --- clips ---

std::string GraphDesk::NameOfClip(AssetId clip) const
{
	const AssetEntry* entry = clip ? m_Workspace.Edited.Assets().Find(clip) : nullptr;
	return entry ? entry->Name : clip ? "Missing" : "";
}

std::shared_ptr<const Animation> GraphDesk::ClipOf(AssetId clip)
{
	AssetDatabase& assets = m_Workspace.Edited.Assets();
	if (m_ClipsOf != assets.Revision())
	{
		m_ClipsOf = assets.Revision();
		m_Clips.clear();
	}
	const auto [held, isNew] = m_Clips.try_emplace(clip);
	if (isNew && assets.Find(clip))
		if (const auto loaded = assets.Load<Animation>(clip))
			held->second = *loaded;
	return held->second;
}

} // namespace Engine::Editor::Ui
