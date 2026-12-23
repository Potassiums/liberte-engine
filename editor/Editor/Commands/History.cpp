#include "Editor/Commands/History.h"

namespace Engine::Editor
{

void History::Add(std::string label, ChangeList changes, const std::string& mergeKey, std::vector<EntityId> selected)
{
	changes.RemoveUnchanged();
	if (changes.IsEmpty())
		return;
	m_Steps.resize(m_Position);
	const uint64_t state = changes.TouchesScene() ? ++m_LastState : State();
	if (!mergeKey.empty() && m_Position > 0 && m_Steps.back().MergeKey == mergeKey)
	{
		m_Steps.back().Changes.Append(std::move(changes));
		m_Steps.back().State = state;
		return;
	}
	if (m_Steps.size() == MostSteps)
	{
		m_FirstState = m_Steps.front().State;
		m_Steps.erase(m_Steps.begin());
		m_Position--;
	}
	m_Steps.push_back({std::move(label), std::move(changes), mergeKey, state, std::move(selected), {}});
	m_Position++;
}

void History::EndMerging()
{
	if (m_Position > 0)
		m_Steps[m_Position - 1].MergeKey.clear();
}

void History::Clear()
{
	m_Steps.clear();
	m_Position = 0;
	m_FirstState = ++m_LastState;
}

void History::Undo(const Document& document, std::vector<EntityId>& selected)
{
	assert(CanUndo());
	EndMerging();
	Step& step = m_Steps[--m_Position];
	step.Changes.Undo(document);
	step.SelectedAfter = std::exchange(selected, step.SelectedBefore);
}

void History::Redo(const Document& document, std::vector<EntityId>& selected)
{
	assert(CanRedo());
	const Step& step = m_Steps[m_Position++];
	step.Changes.Redo(document);
	selected = step.SelectedAfter;
}

} // namespace Engine::Editor
