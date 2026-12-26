#pragma once
// The Interface page for the tests of it: with a Canvas, and with words for what is where.
#include "Editor/WindowFixture.h"
#include "Engine/Interface/InterfaceComponents.h"

#include <doctest/doctest.h>

#include <format>

namespace Engine::Editor
{

// A project with the page in front, and a Canvas of 480 by 270 at 100 %: a unit is a pixel of the window.
struct PageFixture : WindowFixture
{
	PageFixture()
		: WindowFixture(false, {1900, 1000})
	{
		MakeProject();
		HalveBelowViewport();
		Shared().Show(Ui::PanelId::GameInterface);
		Rest();
	}
	std::string Make(const std::string& arguments)
	{
		const std::string id = Run("Interface.Create", arguments).Find("Entity")->AsString();
		Rest();
		return id;
	}
	void MakeCanvas()
	{
		Top = Make(R"({"Kind": "Canvas", "Size": [480, 270]})");
		PlainSize();
		Click("Interface/##snap to others"); // Off, until a test is about that.
		Rest();
	}
	void Zoom(const char* choice) // Out of the menu of that pill.
	{
		Click("Interface/zoom");
		Rest();
		Click(choice);
		Rest();
	}
	void PlainSize() { Zoom("100 %"); }
	// The empty paper, in its middle.
	ImVec2 OnPaper() const { return PlaceOf("Interface/canvas"); }
	std::string Put(const char* kind, const char* name, vec2 low, vec2 size, const std::string& parent = {})
	{
		return Make(std::format(R"({{"Kind": "{}", "Name": "{}", "Parent": "{}", "Low": [{}, {}], "Size": [{}, {}]}})",
			kind, name, parent.empty() ? Top : parent, low.x, low.y, size.x, size.y));
	}
	ImVec2 At(float x, float y, const char* sheet = "Interface/sheet Canvas") // This unit of the Canvas in the window.
	{
		const ImVec2 title = PlaceOf(sheet); // Beside the camera at the upper left.
		return {title.x - 34 + x, title.y + 12 + y};
	}
	void DragBy(std::string_view name, float x, float y)
	{
		const ImVec2 at = PlaceOf(name);
		Drag(at, {at.x + x, at.y + y});
		Rest();
	}
	// The menu that is open: other panels have things of the same names.
	std::string OpenMenu()
	{
		Interface.MakeCurrent();
		const ImVector<ImGuiPopupData>& open = ImGui::GetCurrentContext()->OpenPopupStack;
		REQUIRE_FALSE(open.empty());
		return open.back().Window->Name;
	}
	bool IsInMenu(std::string_view name) { return Has(std::format("{}/{}", OpenMenu(), name)); }
	void Choose(std::string_view name)
	{
		Click(std::format("{}/{}", OpenMenu(), name));
		Rest();
	}
	void With(ImGuiKey mod, const std::function<void()>& what) // While it is held.
	{
		Hold(mod, true);
		what();
		Hold(mod, false);
		Rest();
	}

	// The Content Browser is on another page. Whoever drags something waits on the button of this one.
	void Bring(std::string_view asset)
	{
		Shared().Show(Ui::PanelId::Browser);
		Rest();
		const ImVec2 from = PlaceOf(std::format("Content Browser/{}", asset));
		MoveTo(from);
		Button(true);
		MoveTo({from.x + 10, from.y + 5});
		MoveTo(PlaceOf("##shell/Interface###page Interface"));
		for (int i = 0; i < 40; i++)
			Step();
	}
	void LetGo(ImVec2 at)
	{
		MoveTo({at.x + 5, at.y});
		MoveTo(at);
		Step();
		Button(false);
		Rest();
	}

	std::string PlaceNow(const std::string& id) // "20 30 400 32", as the numbers at the side say it.
	{
		const Json read = Run("Interface.Read", R"({"Width": 480, "Height": 270})");
		for (const Json& screen : read.Find("Canvases")->AsArray())
			for (const Json& box : screen.Find("Boxes")->AsArray())
				if (box.Find("Entity")->AsString() == id)
				{
					std::string out;
					for (const Json& number : box.Find("Pixels")->AsArray())
						out += std::format("{}{:g}", out.empty() ? "" : " ", number.AsReal());
					return out;
				}
		return "nowhere";
	}
	std::string Selected()
	{
		std::string names;
		for (const EntityId id : Shared().Selected())
			names += (names.empty() ? "" : " ") + Editor->Scene().NameOf(Editor->Scene().Find(id));
		return names;
	}
	size_t Steps() { return Run("Edit.History").Find("Done")->AsArray().size(); }
	std::string Named(std::string_view name) // The id of the last one that is called that.
	{
		std::string id;
		for (const World::OutlineEntry& entry : Editor->Scene().Outline())
			if (Editor->Scene().NameOf(entry.At) == name)
				id = Editor->Scene().IdOf(entry.At).ToText();
		REQUIRE_MESSAGE(!id.empty(), "There is no ", std::string(name), " in ", Tree());
		return id;
	}

	std::string Top;
};

} // namespace Engine::Editor
