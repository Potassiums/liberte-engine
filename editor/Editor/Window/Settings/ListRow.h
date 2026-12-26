#pragma once
// A line of a list whose fields stand side by side, as the actions and the collision layers of a project have them.
#include <imgui.h>

#include <string_view>

namespace Engine::Editor::Ui
{

class ListRow
{
public:
	explicit ListRow(float indent = 0); // All widths are points.
	~ListRow();                         // Goes on to the next line.
	ListRow(const ListRow&) = delete;
	ListRow& operator=(const ListRow&) = delete;

	// Each puts the cursor where a field of this width belongs, and returns its width in pixels.
	float Left(float width);
	float Right(float width);
	float Rest();                                                    // All that is left between them.
	void Words(std::string_view text, ImU32 color, float width = 0); // At the left. 0: over all that is left.

private:
	ImVec2 m_At;
	float m_Left = 0, m_Right = 0, m_FieldTop = 0;
};

// The arrow that folds what is below a row. True: it was pressed.
bool FoldButton(const char* id, bool isOpen, float width);
// In as many lines as it takes, between the edges of the page.
void WrappedText(const char* text, ImU32 color, float indent = 0);

} // namespace Engine::Editor::Ui
