// What is seen before the editor's window, as pictures, and its windows as the system has them. None is ever shown.
#include "Editor/Automation/AutomationServer.h"
#include "Editor/SessionFixture.h"
#include "Editor/Window/EditorWindow.h"
#include "Editor/Window/Start/Fulfil.h"
#include "Editor/Window/Start/ProjectsWindow.h"
#include "Editor/Window/Start/SplashPicture.h"
#include "Editor/Window/Start/WarmUp.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Image.h"
#include "Engine/Core/Product.h"
#include "Render/ReferenceImage.h"
#include "TemporaryFolder.h"

#include <GLFW/glfw3.h>
#include <doctest/doctest.h>
#include <imgui_internal.h>

#include <chrono>
#include <ctime>
#include <thread>

#ifdef _WIN32
#include "Programs/ChildProcess.h"

#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
// clang-format off
#include <windows.h>
// clang-format on
#endif

using namespace Engine;
using namespace Engine::Editor;

namespace
{

std::filesystem::path Pictures()
{
	return PathFromUtf8(EDITOR_PROGRAM).parent_path() / "Resources/Start";
}

// The menu drawn into a picture, larger than its points so that small text can be judged.
struct MenuPicture : SessionFixture
{
	MenuPicture()
	{
		const Result<GraphicsDevice*> card = Editor->Card();
		REQUIRE_MESSAGE(card.IsOk(), card.GetError().Describe());
		Card = *card;
		Shelf = std::make_unique<Ui::CardShelf>(Card->Nvrhi());
		Result<std::unique_ptr<Ui::InterfaceRenderer>> renderer = Ui::InterfaceRenderer::Create(Card->Nvrhi());
		REQUIRE_MESSAGE(renderer.IsOk(), renderer.GetError().Describe());
		Renderer = renderer.Take();
	}
	~MenuPicture() { CHECK(Card->ErrorCount() == 0); }

	Image Draw(Ui::ProjectsMenu& menu)
	{
		constexpr float Scale = 1.5f;
		const uvec2 size(uint32_t(Ui::s_ProjectsMenuSize.x * Scale), uint32_t(Ui::s_ProjectsMenuSize.y * Scale));
		nvrhi::TextureDesc desc;
		desc.width = size.x;
		desc.height = size.y;
		desc.format = nvrhi::Format::RGBA8_UNORM;
		desc.isRenderTarget = true;
		desc.initialState = nvrhi::ResourceStates::RenderTarget;
		desc.keepInitialState = true;
		const nvrhi::TextureHandle texture = Card->Nvrhi()->createTexture(desc);
		const nvrhi::FramebufferHandle target =
			Card->Nvrhi()->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(texture));
		const nvrhi::CommandListHandle commands = Card->Nvrhi()->createCommandList();
		const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
		bool isWaiting = true;
		for (int after = 0; after < 3 && std::chrono::steady_clock::now() < end; after += isWaiting ? 0 : 1)
		{
			Ui.MakeCurrent();
			ImGui::GetIO().DisplaySize = {float(size.x), float(size.y)};
			ImGui::GetIO().DeltaTime = 1.0f / 60;
			Ui.Begin(Scale);
			ImGui::SetNextWindowPos({0, 0});
			ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
			ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
			ImGui::Begin("menu", nullptr, ImGuiWindowFlags_NoDecoration);
			ImGui::PopStyleVar();
			menu.Draw(&Frame);
			ImGui::End();
			Ui.End();
			isWaiting = menu.IsWaiting();
			commands->open();
			Shelf->Upload(commands);
			Renderer->Draw(commands, target, Ui.Picture());
			commands->close();
			Card->Nvrhi()->executeCommandList(commands);
			std::this_thread::sleep_for(std::chrono::milliseconds(isWaiting ? 5 : 0));
		}
		CHECK_FALSE(isWaiting);
		Result<Image> image = Card->ReadBack(texture);
		REQUIRE_MESSAGE(image.IsOk(), image.GetError().Describe());
		return image.Take();
	}

	GraphicsDevice* Card = nullptr;
	Ui::Interface Ui;
	Ui::WindowFrame Frame;
	std::unique_ptr<Ui::CardShelf> Shelf;
	std::unique_ptr<Ui::InterfaceRenderer> Renderer;
};

struct MenuWindowFixture : SessionFixture
{
	MenuWindowFixture()
	{
		Editor->LoadPreferencesFrom(Folder / "Editor.json");
		Result<std::unique_ptr<Ui::ProjectsWindow>> window = Ui::ProjectsWindow::Open(*Editor, false);
		REQUIRE_MESSAGE(window.IsOk(), window.GetError().Describe());
		Window = window.Take();
	}
	~MenuWindowFixture()
	{
		CHECK(glfwGetWindowAttrib(Window->Native(), GLFW_VISIBLE) == GLFW_FALSE);
		CHECK(Editor->Card().Take()->ErrorCount() == 0);
	}

	Tests::TemporaryFolder Folder;
	std::unique_ptr<Ui::ProjectsWindow> Window;
};

} // namespace

TEST_SUITE_BEGIN("StartScreens");

TEST_CASE("The splash screen looks as it was approved")
{
	Result<Ui::SplashLayers> layers = Ui::LoadSplashGround(Pictures(), 1);
	REQUIRE_MESSAGE(layers.IsOk(), layers.GetError().Describe());
	Ui::SplashPicture picture(layers.Take(), "Version 0.1.0");
	Result<Ui::SplashLayers> lights = Ui::LoadSplashLights(Pictures(), 1);
	REQUIRE_MESSAGE(lights.IsOk(), lights.GetError().Describe());
	picture.Add(lights.Take());
	CHECK_EQ(Tests::CheckAgainstReference(
				 "SplashHalfway", picture.Draw({.Step = "Loading assets", .Count = "148 of 236", .Share = 0.62f})),
		"");
	CHECK_EQ(Tests::CheckAgainstReference("SplashReady", picture.Draw({.Step = "Ready", .Share = 1, .Glow = 1})), "");
}

TEST_CASE_FIXTURE(MenuPicture, "The projects menu looks as it was approved")
{
	const Tests::TemporaryFolder folder;
	Preferences settings;
	std::tm noon{.tm_hour = 12, .tm_mday = 1, .tm_mon = 6, .tm_year = 126, .tm_isdst = -1};
	const int64_t now = std::mktime(&noon); // 1 July 2026, wherever this computer is.
	const char* const names[] = {
		"Glass Tower", "A project with a name that is far too long", "Tide Pools", "Gone", "Letters"};
	for (int i = 0; i < 5; i++)
	{
		const std::filesystem::path place = folder / std::format("{}", i);
		if (i != 3)
			REQUIRE(SaveProjectFile(
				place / s_ProjectFileName, {.Name = names[i], .StartScene = i == 0 ? "Scenes/Main.scene" : ""})
					.IsOk());
		settings.Projects.push_back(
			{.Folder = PathToUtf8(place), .Name = names[i], .Opened = i == 4 ? 0 : now - 86400 * 40 * i});
	}
	const Ui::FileDialogs dialogs{.AskForFolder = [](const std::string&) { return std::nullopt; },
		.AskForFiles = {},
		.Reveal = [](const std::filesystem::path&) {}};
	Ui::ProjectsMenu menu({.Settings = settings,
		.Dialogs = dialogs,
		.Pictures = Shelf.get(),
		.ProgramPictures = Pictures(),
		.ProjectPictures = folder / "Pictures",
		.Clock = [&] { return now; }});
	Image green(704, 528);
	for (uint32_t y = 0; y < green.Height; y++)
		for (uint32_t x = 0; x < green.Width; x++)
			for (int c = 0; c < 4; c++)
				green.At(x, y)[c] = uint8_t(c == 3 ? 255 : c == 1 ? 90 + y / 6 : 40 + x / 12);
	REQUIRE(WriteFile(Ui::PictureOfProject(folder / "Pictures", settings.Projects[0].Folder), EncodePng(green)).IsOk());

	menu.Reset();
	Image recent = Draw(menu);
	// The project's folder is another one on every computer and with every run, so what is written of it is covered.
	const auto coverFolder = [](Image& image)
	{
		for (uint32_t y = 939; y < 972; y++)
			for (uint32_t x = 468; x < 1410; x++)
				for (int c = 0; c < 3; c++)
					image.At(x, y)[c] = 0x1B;
	};
	coverFolder(recent);
	CHECK_EQ(Tests::CheckAgainstReference("ProjectsMenuRecent", recent), "");

	// While one is opened the menu stays, and says how far that is.
	menu.ShowOpening({.What = Ui::ProjectWish::Kind::Open, .Folder = folder / "2", .Name = "Tide Pools"},
		{.Step = LoadStep::Assets, .Done = 148, .All = 236});
	Image opening = Draw(menu);
	coverFolder(opening);
	CHECK_EQ(Tests::CheckAgainstReference("ProjectsMenuOpening", opening), "");
	menu.Say("");

	// A new one goes beside the last one, which is only there while the menu looks for it.
	settings.Projects.insert(settings.Projects.begin(), {.Folder = "X:/Projects/Last", .Name = "Last"});
	menu.Reset(true);
	settings.Projects.erase(settings.Projects.begin());
	CHECK_EQ(Tests::CheckAgainstReference("ProjectsMenuNew", Draw(menu)), "");
}

TEST_CASE_FIXTURE(MenuWindowFixture, "The menu's window goes on until something is wanted")
{
	int rounds = 0;
	bool isShown = false;
	const auto work = [&]
	{
		CHECK(isShown);
		if (++rounds == 4)
			glfwSetWindowShouldClose(Window->Native(), GLFW_TRUE);
		return true;
	};
	CHECK(Window->Run(work, [&] { isShown = true; }).What == Ui::ProjectWish::Kind::Close);
	CHECK(rounds == 4);
	// Somebody else had a reason to end it.
	glfwSetWindowShouldClose(Window->Native(), GLFW_FALSE);
	CHECK(Window->Run([] { return false; }, [] {}).What == Ui::ProjectWish::Kind::None);
	// What is loaded then is told in the same window, and most of it is left out where it comes too fast.
	for (size_t done = 0; done <= 1000; done++)
		Window->ShowOpening({.Step = LoadStep::Assets, .Done = done, .All = 1000});
	CHECK_FALSE(glfwWindowShouldClose(Window->Native()));
}

#ifdef _WIN32

TEST_CASE_FIXTURE(MenuWindowFixture, "The menu's window has no frame, and is moved by the glass and its upper edge")
{
	Window->Run([] { return false; }, [] {});
	const HWND native = glfwGetWin32Window(Window->Native());
	RECT whole{}, room{};
	GetWindowRect(native, &whole);
	GetClientRect(native, &room);
	CHECK(whole.right - whole.left == room.right);
	CHECK(whole.bottom - whole.top == room.bottom);
	CHECK(std::abs(float(room.right) / float(room.bottom) - 1280.0f / 736) < 0.01f);
	const auto whatIsAt = [&](float x, float y) // Points.
	{
		const float scale = float(room.right) / 1280;
		POINT at{LONG(x * scale), LONG(y * scale)};
		ClientToScreen(native, &at);
		return SendMessageW(native, WM_NCHITTEST, 0, MAKELPARAM(at.x, at.y));
	};
	CHECK(whatIsAt(140, 500) == HTCAPTION);
	CHECK(whatIsAt(700, 10) == HTCAPTION);
	CHECK(whatIsAt(1, 1) == HTCAPTION); // It has one size only.
	CHECK(whatIsAt(1260, 10) == HTCLIENT);
	CHECK(whatIsAt(1220, 10) == HTCLIENT);
	CHECK(whatIsAt(700, 150) == HTCLIENT);
}

namespace
{

// The program as somebody starts it, but for its windows, with a user's folder of its own.
struct ProgramFixture
{
	ProgramFixture() { _wputenv_s(L"ENGINE_USER_FOLDER", (Folder / "User").c_str()); }
	~ProgramFixture() { _wputenv_s(L"ENGINE_USER_FOLDER", L""); }

	static RpcClient Find()
	{
		Result<RpcClient> client = Error{"not yet"};
		for (int i = 0; i < 400 && !client; i++)
		{
			Sleep(50);
			client = RunningEditor::Find();
		}
		REQUIRE_MESSAGE(client.IsOk(), client.GetError().Describe());
		return client.Take();
	}
	static Json Call(RpcClient& client, std::string_view command, const Json& arguments = Json::MakeObject())
	{
		const Result<Json> answer = client.Call(command, arguments);
		REQUIRE_MESSAGE(answer.IsOk(), answer.GetError().Describe());
		return *answer;
	}

	Tests::TemporaryFolder Folder;
};

} // namespace

TEST_CASE_FIXTURE(
	ProgramFixture, "With a project that is not there the program waits in the menu, and others can use it")
{
	const std::string wrong = PathToUtf8(Folder / "Nowhere");
	Tests::ChildProcess editor(EDITOR_PROGRAM, {"--hidden", "--project", wrong});
	RpcClient client = Find();
	Sleep(300);
	CHECK(Call(client, "Editor.State").Find("Project")->IsNull());
	SUBCASE("It ends when it is told to")
	{
		Call(client, "Editor.Quit");
	}
	SUBCASE("It goes on when another program opens a project")
	{
		REQUIRE(SaveProjectFile(Folder / "Game" / s_ProjectFileName, {.Name = "Game"}).IsOk());
		Call(client, "Project.Open", Json::MakeObject({{"Folder", PathToUtf8(Folder / "Game")}}));
		CHECK_FALSE(Call(client, "Editor.State").Find("Project")->IsNull());
		Call(client, "Editor.Quit");
	}
	CHECK(editor.WaitForEnd() == 0);
}

#endif

TEST_CASE("The first picture of a project does not wait for shaders")
{
	SessionFixture fixture;
	std::vector<LoadProgress> told;
	const Result<void> ready =
		Ui::WarmUp(*fixture.Editor, [&](const LoadProgress& progress) { told.push_back(progress); });
	REQUIRE_MESSAGE(ready.IsOk(), ready.GetError().Describe());
	CHECK((*fixture.Editor->Card())->ErrorCount() == 0);
	REQUIRE(told.size() >= 3);
	CHECK(told.front().Step == LoadStep::Graphics);
	CHECK(told.back().Step == LoadStep::Shaders);
	CHECK(told.back().Done < told.back().All);
	CHECK(fixture.Editor->Shown().Count() == 0); // It had a world of its own.
}

TEST_CASE("How a project looked is kept for the menu when it is closed")
{
	const Tests::TemporaryFolder folder;
	SessionFixture fixture;
	Session& session = *fixture.Editor;
	session.LoadPreferencesFrom(folder / "Editor.json");
	const std::filesystem::path first = folder / "First", second = folder / "Second";
	const auto pictureOf = [&](const std::filesystem::path& project)
	{ return Ui::PictureOfProject(session.ProjectPictures(), PathToUtf8(std::filesystem::weakly_canonical(project))); };
	{
		Result<std::unique_ptr<Ui::EditorWindow>> window = Ui::EditorWindow::Open(session, false);
		REQUIRE_MESSAGE(window.IsOk(), window.GetError().Describe());
		const auto create = [&](const std::filesystem::path& project)
		{
			const Ui::ProjectWish wish{
				.What = Ui::ProjectWish::Kind::Create, .Folder = project, .Name = "A", .Start = ProjectStart::PlayArea};
			REQUIRE(Ui::Fulfil(session, wish).IsOk());
		};
		create(first);
		CHECK_FALSE(std::filesystem::exists(pictureOf(first)));
		create(second);
		CHECK(std::filesystem::exists(pictureOf(first)));
		CHECK_FALSE(std::filesystem::exists(pictureOf(second)));
	}
	const Result<Image> kept = LoadPicture(pictureOf(second));
	REQUIRE_MESSAGE(kept.IsOk(), kept.GetError().Describe());
	CHECK(uvec2(kept->Width, kept->Height) == uvec2(704, 528));
	uint8_t darkest = 255, brightest = 0;
	for (uint32_t y = 0; y < kept->Height; y++)
		for (uint32_t x = 0; x < kept->Width; x++)
		{
			darkest = std::min(darkest, kept->At(x, y)[1]);
			brightest = std::max(brightest, kept->At(x, y)[1]);
		}
	CHECK(brightest - darkest > 100); // There is something in it.
}

TEST_CASE("The kept picture waits for shaders that are still being compiled")
{
	const Tests::TemporaryFolder folder;
	SessionFixture fixture;
	Session& session = *fixture.Editor;
	session.LoadPreferencesFrom(folder / "Editor.json");
	REQUIRE(session.CreateProject(folder / "Green", "Green").IsOk());
	const std::string shader = fixture.Run("Shader.Create", R"({"Path": "Green.shader"})").Find("Asset")->AsString();
	const std::string material =
		fixture
			.Run("Asset.Create",
				R"({"Path": "Green.material", "Values": {"IsUnlit": true, "Shader": ")" + shader + "\"}}")
			.Find("Asset")
			->AsString();
	fixture.Run("Entity.Create", R"({"Name": "Cube", "Components": {"MeshRenderer": {"Mesh": ")" +
									 BuiltInMesh("Cube").ToText() + R"(", "Materials": [")" + material + "\"]}}}");
	session.View().LookAt({0, 0, 2}, {0, 0, 0});
	fixture.Run(
		"Shader.Set", R"({"Shader": ")" + shader + R"(", "Nodes": [{"Id": 1, "Values": {"BaseColor": [0, 1, 0]}}]})");
	Ui::KeepPicture(session); // At once, as if it was closed right after that.

	const Result<Image> kept =
		LoadPicture(Ui::PictureOfProject(session.ProjectPictures(), PathToUtf8(session.ProjectFolder())));
	REQUIRE_MESSAGE(kept.IsOk(), kept.GetError().Describe());
	const uint8_t* middle = kept->At(kept->Width / 2, kept->Height / 2);
	CHECK(middle[1] > 200);
	CHECK(middle[0] < 180); // The tone curve makes it paler.
	CHECK(middle[2] < 130);
}

TEST_SUITE_END();
