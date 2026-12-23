#include "Editor/Commands/History.h"

namespace Engine::Editor
{

void History::Add(std::string label, ChangeList changes, const std::string& mergeKey)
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
	m_Steps.push_back({std::move(label), std::move(changes), mergeKey, state});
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

void History::Undo(const Document& document)
{
	assert(CanUndo());
	EndMerging();
	m_Steps[--m_Position].Changes.Undo(document);
}

void History::Redo(const Document& document)
{
	assert(CanRedo());
	m_Steps[m_Position++].Changes.Redo(document);
}

} // namespace Engine::Editor
