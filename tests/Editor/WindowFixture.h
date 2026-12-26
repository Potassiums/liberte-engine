#pragma once
// The whole of the editor's window without a window: with a mouse and a keyboard that a test moves.
#include "Editor/SessionFixture.h"
#include "Editor/Window/Interface.h"
#include "Editor/Window/Shell.h"
#include "Editor/Window/Widgets.h"
#include "Engine/Core/File.h"
#include "TemporaryFolder.h"

#include <doctest/doctest.h>

namespace Engine::Editor
{

struct WindowFixture : SessionFixture
{
	explicit WindowFixture(bool hasCard = false, ImVec2 size = {1600, 900}, float scale = 1,
		std::vector<System> systems = {MakeMover()}, PluginFolders plugins = {})
		: SessionFixture(std::move(systems), std::move(plugins)),
		  Size(size),
		  Scale(scale),
		  Window(std::make_unique<Ui::Shell>(*Editor)),
		  Book(Interface.NameItems())
	{
		// A clipboard of its own: the other one belongs to whoever is working on this computer, and is not there while
		// another program holds it.
		Interface.MakeCurrent();
		ImGuiPlatformIO& platform = ImGui::GetPlatformIO();
		platform.Platform_ClipboardUserData = &Clipboard;
		platform.Platform_GetClipboardTextFn = [](ImGuiContext*) -> const char*
		{ return static_cast<std::string*>(ImGui::GetPlatformIO().Platform_ClipboardUserData)->c_str(); };
		platform.Platform_SetClipboardTextFn = [](ImGuiContext*, const char* text)
		{ *static_cast<std::string*>(ImGui::GetPlatformIO().Platform_ClipboardUserData) = text; };
		Shared().Frame.HasCard = hasCard;
		if (!hasCard)
			AfterPicture = [this] { Interface.SkipDrawing(); };
		Rest();
	}

	Ui::Workspace& Shared() { return Window->Shared(); }
	void MakeProject(const char* name = "Courtyard")
	{
		Run("Project.Create", WriteJson(Json::MakeObject({{"Folder", PathToUtf8(Folder / name)}, {"Name", name}})));
		Rest();
	}

	// One picture.
	void Step()
	{
		Interface.MakeCurrent();
		ImGuiIO& io = ImGui::GetIO();
		io.DisplaySize = Size;
		io.DeltaTime = 1.0f / 60;
		Interface.Begin(Scale);
		Window->Draw();
		Interface.End();
		if (Interface.Mistakes().size() > KnownMistakes)
			for (const std::string& mistake : Interface.Mistakes())
				FAIL_CHECK("The window is not put together well. ", mistake);
		KnownMistakes = Interface.Mistakes().size();
		if (AfterPicture)
			AfterPicture();
	}
	void Rest() // Until everything new has found its place.
	{
		for (int i = 0; i < 8; i++)
			Step();
	}

	// --- the mouse and the keys ---

	const Ui::ItemBook::Item& Item(std::string_view name) const
	{
		const Ui::ItemBook::Item* item = Book.Find(name);
		REQUIRE_MESSAGE(item, "There is no ", std::string(name), " but ", Book.ListOf());
		return *item;
	}
	bool Has(std::string_view name) const { return Book.Find(name) != nullptr; }
	ImVec2 PlaceOf(std::string_view name) const { return Item(name).Place.GetCenter(); }
	void MoveTo(ImVec2 at)
	{
		Interface.MakeCurrent();
		ImGui::GetIO().AddMousePosEvent(at.x, at.y);
		Step();
	}
	void Button(bool isDown, int button = 0)
	{
		Interface.MakeCurrent();
		ImGui::GetIO().AddMouseButtonEvent(button, isDown);
		Step();
	}
	void ClickAt(ImVec2 at, int button = 0)
	{
		MoveTo(at);
		Button(true, button);
		Button(false, button);
		Step();
	}
	void Click(std::string_view name, int button = 0) { ClickAt(PlaceOf(name), button); }
	void ClickTab(const char* panel) // "Lighting": brings it to the front.
	{
		Interface.MakeCurrent();
		const ImGuiWindow* window = ImGui::FindWindowByName(Ui::PanelName(panel).c_str());
		REQUIRE(window);
		REQUIRE(window->DockNode);
		ClickAt(window->DC.DockTabItemRect.GetCenter());
	}
	void DoubleClick(std::string_view name)
	{
		const ImVec2 at = PlaceOf(name);
		ClickAt(at);
		ClickAt(at);
	}
	void Drag(ImVec2 from, ImVec2 to)
	{
		MoveTo(from);
		Button(true);
		for (int i = 1; i <= 4; i++)
			MoveTo({from.x + (to.x - from.x) * float(i) / 4, from.y + (to.y - from.y) * float(i) / 4});
		Step();
		Button(false);
		Step();
	}
	// Pulls the edge between the viewport and what lies below it to the middle, for pages that need more room.
	void HalveBelowViewport()
	{
		const ImRect above = Item("Viewport/picture").Place;
		const float bottom = ImGui::FindWindowByName(Ui::PanelName("Content Browser").c_str())->Rect().Max.y;
		Drag({above.Min.x + 40, above.Max.y + 1}, {above.Min.x + 40, std::floor((above.Min.y + bottom) / 2)});
		Rest();
	}
	void Wheel(ImVec2 at, float by) // Above 0: up.
	{
		MoveTo(at);
		ImGui::GetIO().AddMouseWheelEvent(0, by);
		Rest();
	}
	void Hold(ImGuiKey key, bool isDown)
	{
		Interface.MakeCurrent();
		ImGui::GetIO().AddKeyEvent(key, isDown);
		Step();
	}
	void Press(ImGuiKeyChord keys)
	{
		Interface.MakeCurrent();
		ImGuiIO& io = ImGui::GetIO();
		for (const ImGuiKey mod : {ImGuiMod_Ctrl, ImGuiMod_Shift, ImGuiMod_Alt})
			if (keys & mod)
				io.AddKeyEvent(mod, true);
		Hold(static_cast<ImGuiKey>(keys & ~ImGuiMod_Mask_), true);
		Hold(static_cast<ImGuiKey>(keys & ~ImGuiMod_Mask_), false);
		for (const ImGuiKey mod : {ImGuiMod_Ctrl, ImGuiMod_Shift, ImGuiMod_Alt})
			if (keys & mod)
				io.AddKeyEvent(mod, false);
		Step();
	}
	void Type(const char* text)
	{
		Interface.MakeCurrent();
		ImGui::GetIO().AddInputCharactersUTF8(text);
		Step();
		Step();
	}

	Tests::TemporaryFolder Folder;
	std::string Clipboard;
	ImVec2 Size;
	float Scale;
	std::function<void()> AfterPicture;
	size_t KnownMistakes = 0; // In how the window is put together: each fails its test once.
	Ui::Interface Interface;
	std::unique_ptr<Ui::Shell> Window;
	Ui::ItemBook& Book;
};

} // namespace Engine::Editor
