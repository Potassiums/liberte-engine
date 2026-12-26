#pragma once
// The steps that can be undone and redone.
#include "Editor/Commands/Change.h"

namespace Engine::Editor
{

class History
{
public:
	// The oldest are forgotten beyond this many.
	static constexpr size_t MostSteps = 1000;

	struct Step
	{
		std::string Label;
		std::string About; // The names of what was changed, as they were then.
		ChangeList Changes;
		// Steps with the same key that follow each other directly become one: all that is changed while the mouse
		// button stays down. Empty: never.
		std::string MergeKey;
		uint64_t State = 0;  // Names what the scene is after it.
		uint64_t Number = 0; // Of this step only, for whoever wants to know whether it is done or undone.
		// What was selected when it was made and when it was undone. Going back and forth selects it again, so that one
		// sees what changes.
		std::vector<EntityId> SelectedBefore, SelectedAfter;
	};

	// What was undone before can then no longer be redone. A step without changes is not added.
	void Add(std::string label, ChangeList changes, const std::string& mergeKey = {},
		std::vector<EntityId> selected = {}, std::string about = {});
	void EndMerging();
	void Clear();

	bool CanUndo() const { return m_Position > 0; }
	bool CanRedo() const { return m_Position < m_Steps.size(); }
	void Undo(const Document& document, std::vector<EntityId>& selected);
	void Redo(const Document& document, std::vector<EntityId>& selected);

	const std::vector<Step>& Steps() const { return m_Steps; }
	size_t Position() const { return m_Position; } // How many of the steps are done.

	// The same number means the same scene, also after going back and forth.
	uint64_t State() const { return StateAt(m_Position); }
	uint64_t StateAt(size_t position) const { return position == 0 ? m_FirstState : m_Steps[position - 1].State; }

private:
	std::vector<Step> m_Steps;
	size_t m_Position = 0;
	uint64_t m_FirstState = 0;
	uint64_t m_LastState = 0;
	uint64_t m_LastNumber = 0;
};

} // namespace Engine::Editor
