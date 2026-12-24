#pragma once
// Code to be read, with the numbers of its lines.
#include <imgui.h>

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace Engine::Editor::Ui
{

class CodeView
{
public:
	struct Look
	{
		std::string_view Remark = "//";                 // Lines that begin with it are fainter.
		std::function<ImU32(size_t line)> ColorOf = {}; // Behind a line, counted from 0. 0: none.
	};

	void Set(std::string code);
	const std::string& Code() const { return m_Code; }
	void Draw(const char* id, ImVec2 size, const Look& look);

private:
	std::string m_Code;
	std::vector<std::string_view> m_Lines;
};

} // namespace Engine::Editor::Ui
