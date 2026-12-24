#pragma once
// The Output Log, and the History of what was done to the scene.
#include "Editor/Window/Panel.h"

#include <deque>

namespace Engine::Editor::Ui
{

class LogPanel final : public Panel
{
public:
	void Update(Workspace& workspace) override;
	void Draw(Workspace& workspace) override;
	// The last error, or without one the last warning. Null: there is neither.
	const LogEntry* Worst() const;

private:
	struct Entry
	{
		LogEntry Line;
		int Times = 1; // How often it was said in a row.
	};

	void DrawBar(Workspace& workspace);
	void Arrange();
	void Download(Workspace& workspace) const;
	void Clear();

	std::deque<Entry> m_Entries;
	uint64_t m_LastNumber = 0;
	std::array<size_t, 4> m_Counts{}; // Of each level.
	std::string m_Search;
	bool m_HasMessages = true, m_HasWarnings = true, m_HasErrors = true;
	bool m_IsOld = true;
	std::vector<size_t> m_Lines; // Those that are shown.
	size_t m_Longest = 0;        // Letters.
	bool m_IsAtEnd = true;       // Follows the newest line until one scrolls up.
	std::string m_Picked;
};

class HistoryPanel final : public Panel
{
public:
	void Draw(Workspace& workspace) override;

private:
	size_t m_Seen = 0;
};

} // namespace Engine::Editor::Ui
