#include "Editor/Session.h"

#include "Editor/Commands/EntityCommands.h"
#include "Editor/Commands/SessionCommands.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Log.h"
#include "Engine/World/Scene.h"

#include <format>

namespace Engine::Editor
{

Session::Session(const ComponentRegistry& components)
	: m_Components(components)
{
	AddEntityCommands(m_Commands);
	AddSessionCommands(m_Commands, *this);
	NewScene();
}

bool Session::IsModified() const
{
	return m_History.State() != m_SavedState || !m_GroupChanges.IsEmpty();
}

Result<Json> Session::Run(std::string_view command, const Json& arguments, const RunOptions& options)
{
	const Command* found = m_Commands.Find(command);
	if (!found)
		return Error{m_Commands.DescribeUnknown(command)};
	AnyValue values(*found->Arguments);
	if (const Result<void> good = FromJson(*found->Arguments, values.Data(), arguments, found->Id); !good)
		return good.GetError();
	if (found->Kind == CommandKind::Action)
		return found->Run(nullptr, values.Data());

	EditContext edit(*m_World);
	Result<Json> result = found->Run(&edit, values.Data());
	if (!result)
	{
		edit.Rollback();
		return result;
	}
	if (m_OpenGroups > 0)
		m_GroupChanges.Append(edit.TakeChanges());
	else
		m_History.Add(found->Label, edit.TakeChanges(), options.MergeKey);
	return result;
}

void Session::NewScene()
{
	m_World = std::make_unique<World>(m_Components);
	m_ScenePath.clear();
	m_OpenGroups = 0;
	m_GroupChanges.Clear();
	m_History.Clear();
	m_SavedState = m_History.State();
}

Result<std::vector<Error>> Session::OpenScene(const std::filesystem::path& path)
{
	Result<LoadedScene> scene = LoadSceneFile(path, m_Components);
	if (!scene)
		return scene.GetError();
	NewScene();
	m_World = std::move(scene->Content);
	m_ScenePath = path;
	for (const Error& problem : scene->Problems)
		Log::Warning("Scene", "{}", problem.Describe());
	Log::Info("Scene", "Opened {} ({} entities)", PathToUtf8(path), m_World->Count());
	return std::move(scene->Problems);
}

Result<void> Session::SaveScene(const std::filesystem::path& path)
{
	if (m_OpenGroups > 0)
		return GroupIsOpen("saving");
	if (const Result<void> good = SaveSceneFile(path, *m_World); !good)
		return good;
	m_ScenePath = path;
	m_History.EndMerging();
	m_SavedState = m_History.State();
	Log::Info("Scene", "Saved {}", PathToUtf8(path));
	return {};
}

Result<std::string> Session::Undo()
{
	if (m_OpenGroups > 0)
		return GroupIsOpen("undoing");
	if (!m_History.CanUndo())
		return Error{"there is nothing to undo"};
	m_History.Undo(*m_World);
	return m_History.Steps()[m_History.Position()].Label;
}

Result<std::string> Session::Redo()
{
	if (m_OpenGroups > 0)
		return GroupIsOpen("redoing");
	if (!m_History.CanRedo())
		return Error{"there is nothing to redo"};
	m_History.Redo(*m_World);
	return m_History.Steps()[m_History.Position() - 1].Label;
}

void Session::BeginGroup(std::string label)
{
	if (m_OpenGroups++ == 0)
		m_GroupLabel = std::move(label);
}

Result<void> Session::EndGroup()
{
	if (m_OpenGroups == 0)
		return Error{"no group is open. Edit.BeginGroup opens one"};
	if (--m_OpenGroups == 0)
		m_History.Add(std::move(m_GroupLabel), std::exchange(m_GroupChanges, {}));
	return {};
}

Result<void> Session::CancelGroup()
{
	if (m_OpenGroups == 0)
		return Error{"no group is open. Edit.BeginGroup opens one"};
	m_OpenGroups = 0;
	std::exchange(m_GroupChanges, {}).Undo(*m_World);
	return {};
}

Error Session::GroupIsOpen(std::string_view what) const
{
	return Error{
		std::format("the group \"{}\" is still open. Close it with Edit.EndGroup or Edit.CancelGroup before {}",
			m_GroupLabel, what)};
}

} // namespace Engine::Editor
