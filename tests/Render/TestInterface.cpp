// What the editor's window is made of, drawn into a texture.
#include "Editor/Window/InterfaceRenderer.h"
#include "Editor/Window/Widgets.h"
#include "Editor/WindowFixture.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Core/File.h"
#include "Render/Stage.h"

#include <doctest/doctest.h>

#include <functional>

namespace
{

using namespace Engine;
using namespace Engine::Editor;

// The interface at this size and scale, after as many pictures as it takes to come to rest.
Image DrawInterface(GraphicsDevice& card, uvec2 size, float scale, const std::function<void()>& contents)
{
	nvrhi::IDevice* device = card.Nvrhi();
	const nvrhi::TextureHandle texture = device->createTexture(nvrhi::TextureDesc()
			.setWidth(size.x)
			.setHeight(size.y)
			.setFormat(nvrhi::Format::RGBA8_UNORM)
			.setIsRenderTarget(true)
			.enableAutomaticStateTracking(nvrhi::ResourceStates::RenderTarget));
	const nvrhi::FramebufferHandle target =
		device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(texture));
	Result<std::unique_ptr<Ui::InterfaceRenderer>> renderer = Ui::InterfaceRenderer::Create(device);
	REQUIRE(renderer);
	Ui::Interface interface;
	const nvrhi::CommandListHandle commands = device->createCommandList();
	for (int i = 0; i < 4; i++)
	{
		interface.MakeCurrent();
		ImGuiIO& io = ImGui::GetIO();
		io.DisplaySize = ImVec2(float(size.x), float(size.y));
		io.DeltaTime = 1.0f / 60;
		interface.Begin(scale);
		contents();
		interface.End();
		commands->open();
		commands->clearTextureFloat(texture, nvrhi::AllSubresources, nvrhi::Color(0, 0, 0, 1));
		(*renderer)->Draw(commands, target, interface.Picture());
		commands->close();
		device->executeCommandList(commands);
	}
	Result<Image> image = card.ReadBack(texture);
	REQUIRE(image);
	return image.Take();
}

void ShowWidgets()
{
	using namespace Ui;
	const ImGuiViewport* screen = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos(screen->Pos);
	ImGui::SetNextWindowSize(screen->Size);
	ImGui::Begin("Widgets", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove);
	Button("Save", Icon::Save);
	ImGui::SameLine();
	Button("Modelling", Icon::Cube, {.IsOn = true});
	ImGui::SameLine();
	Button("Create", Icon::Plus, {.IsFlat = false, .Opens = true});
	ImGui::SameLine();
	Button("Errors", Icon::Error, {.IsOn = true, .IsQuiet = true, .IconColor = s_Colors.Bad, .Count = "12"});
	ImGui::SameLine();
	Button("Cannot", Icon::Undo, {.IsEnabled = false, .IsFlat = false});
	ToolGap();
	Pill("view", Icon::Perspective, "View", {.Opens = true}, "");
	ImGui::SameLine();
	Pill("snap", Icon::Magnet, "", {.IsOn = true, .Corners = ImDrawFlags_RoundLeft}, "");
	ImGui::SameLine(0, 0);
	Pill("snap to", Icon::Grid, "", {.Opens = true, .Corners = ImDrawFlags_RoundRight}, "");

	static std::string search, words = "Wall by the gate";
	static double x = -12.5, y = 0.25, share = 0.35;
	static bool isOn = true, isOff = false, isOpen = true;
	static int choice = 1;
	static vec4 color(1.0f, 0.45f, 0.1f, 1);
	const std::string choices[] = {"Point", "Spot", "Sun"};
	Section("Transform", isOpen, Icon::Move, "changed");
	constexpr const char* names[] = {"##x", "##y", "##z"};
	constexpr const char* letters[] = {"X", "Y", "Z"};
	double* numbers[] = {&x, &y, &x};
	for (int i = 0; i < 3; i++)
	{
		NumberField(names[i], *numbers[i],
			{.Unit = "m", .IsMixed = i == 2, .Axis = s_Colors.Axis(i), .Letter = letters[i]}, Pixels(120));
		ImGui::SameLine();
	}
	ImGui::NewLine();
	NumberField("##share", share, {.Low = 0, .High = 1}, Pixels(180));
	ImGui::SameLine();
	CheckBox("##on", isOn);
	ImGui::SameLine();
	CheckBox("##off", isOff);
	ImGui::SameLine();
	CheckBox("##some", isOff, true);
	ImGui::SameLine();
	ChoiceField("##choice", choice, choices, Pixels(140));
	ImGui::SameLine();
	ColorField("##color", color, false, Pixels(120));
	SearchField("search", "Search", search, Pixels(240));
	ImGui::SameLine();
	TextField("##words", words, Pixels(240));

	const float size = Pixels(20), step = Pixels(30);
	ImVec2 at = ImGui::GetCursorScreenPos();
	const float left = at.x;
	for (int i = 1; i < int(Icon::Count); i++)
	{
		DrawIcon(ImGui::GetWindowDrawList(), Icon(i), at, size, s_Colors.Text);
		at.x += step;
		if (at.x + step > screen->Size.x)
			at = ImVec2(left, at.y + step);
	}
	at = ImVec2(left, at.y + step);
	const FolderLook looks[] = {
		{}, {.IsOpen = true}, {.Mark = Icon::Sphere}, {.Mark = Icon::Sun, .Color = IM_COL32(190, 90, 60, 255)}};
	for (const FolderLook& look : looks)
	{
		DrawFolder(ImGui::GetWindowDrawList(), at, Pixels(72), look);
		at.x += Pixels(84);
	}
	ImGui::End();
}

// The whole window, drawn as the program does it.
struct WindowStage : WindowFixture
{
	explicit WindowStage(ImVec2 size = {1600, 900}, float scale = 1)
		: WindowFixture(true, size, scale)
	{
		Card = Editor->Card().Take();
		nvrhi::IDevice* device = Card->Nvrhi();
		Texture = device->createTexture(nvrhi::TextureDesc()
				.setWidth(uint32_t(size.x))
				.setHeight(uint32_t(size.y))
				.setFormat(nvrhi::Format::RGBA8_UNORM)
				.setIsRenderTarget(true)
				.enableAutomaticStateTracking(nvrhi::ResourceStates::RenderTarget));
		Target = device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(Texture));
		Renderer = Ui::InterfaceRenderer::Create(device).Take();
		Commands = device->createCommandList();
		AfterPicture = [this]
		{
			Commands->open();
			Commands->clearTextureFloat(Texture, nvrhi::AllSubresources, nvrhi::Color(0, 0, 0, 1));
			Window->DrawPictures(Commands);
			Renderer->Draw(Commands, Target, Interface.Picture());
			Commands->close();
			Card->Nvrhi()->executeCommandList(Commands);
			// There is no screen that makes it wait, and a picture has only so many buffers to write to.
			Card->Nvrhi()->waitForIdle();
			Card->Nvrhi()->runGarbageCollection();
		};
	}
	Image Picture()
	{
		Rest();
		Result<Image> image = Card->ReadBack(Texture);
		REQUIRE(image);
		return image.Take();
	}

	GraphicsDevice* Card = nullptr;
	nvrhi::TextureHandle Texture;
	nvrhi::FramebufferHandle Target;
	std::unique_ptr<Ui::InterfaceRenderer> Renderer;
	nvrhi::CommandListHandle Commands;
};

// Something to look at: a few shapes on a floor, a lamp, a camera and the sky.
void FillScene(WindowStage& stage)
{
	const auto put = [&](const char* name, const char* shape, vec3 position, vec3 scale, vec4 color, float roughness)
	{
		const std::string material =
			stage
				.Run("Asset.Create",
					WriteJson(Json::MakeObject({{"Path", std::string("Materials/") + name + ".material"},
						{"Values", Json::MakeObject({{"Color", ToJson(color)}, {"Roughness", roughness}})}})))
				.Find("Asset")
				->AsString();
		return stage
			.Run("Entity.Create",
				WriteJson(Json::MakeObject({{"Name", name},
					{"Components", Json::MakeObject({{"Transform", Json::MakeObject({{"Position", ToJson(position)},
																	   {"Scale", ToJson(scale)}})},
									   {"MeshRenderer", Json::MakeObject({{"Mesh", BuiltInMesh(shape).ToText()},
															{"Materials", Json::MakeArray({material})}})}})}})))
			.Find("Entity")
			->AsString();
	};
	put("Floor", "Plane", vec3(0), vec3(20, 1, 20), vec4(0.35f, 0.36f, 0.38f, 1), 0.8f);
	const std::string crate = put("Crate", "Cube", vec3(-1.4f, 0.5f, 0), vec3(1), vec4(0.7f, 0.32f, 0.12f, 1), 0.6f);
	put("Ball", "Sphere", vec3(0.4f, 0.6f, 0.6f), vec3(1.2f), vec4(0.12f, 0.35f, 0.7f, 1), 0.25f);
	put("Pillar", "Cylinder", vec3(2, 1.5f, -1), vec3(0.8f, 3, 0.8f), vec4(0.6f, 0.6f, 0.55f, 1), 0.5f);
	stage.Run("Entity.Create",
		R"({"Name": "Sun", "Components": {"Transform": {"Rotation": [-42, 35, 0]}, "DirectionalLight": {}}})");
	stage.Run("Entity.Create", R"({"Name": "Sky", "Components": {"Atmosphere": {}}})");
	stage.Run("Entity.Create",
		R"({"Name": "Lamp", "Components": {"Transform": {"Position": [-2.6, 2, 1.2]}, "PointLight": {"Color": [1, 0.6, 0.2], "Intensity": 12}}})");
	stage.Run("Entity.Create",
		R"({"Name": "Camera", "Components": {"Transform": {"Position": [3.4, 1.7, 3], "Rotation": [-12, 40, 0]}, "Camera": {}}})");
	stage.Run("View.Set", R"({"From": [4.5, 3.4, 6.5], "At": [0, 0.7, 0]})");
	stage.Run("Selection.Set", WriteJson(Json::MakeObject({{"Entities", Json::MakeArray({crate})}})));
	stage.Shared().Settings().Tool = GizmoTool::Move;
}

} // namespace

TEST_SUITE_BEGIN("Interface");

TEST_CASE("The whole window")
{
	WindowStage stage;
	stage.MakeProject();
	FillScene(stage);
	const Image image = stage.Picture();
	CHECK(Tests::CheckAgainstReference("Window", image) == "");
	CHECK(stage.Card->ErrorCount() == 0);
}

TEST_CASE("The Modelling Mode with a house in the making")
{
	WindowStage stage({1600, 1000});
	stage.MakeProject();
	FillScene(stage);
	stage.Press(ImGuiMod_Shift | ImGuiKey_5);
	stage.Rest();
	const auto at = [&](vec3 place)
	{
		const ImRect picture = stage.Item("Viewport/picture").Place;
		const ViewPicture seen{stage.Editor->View().Eye({}), {picture.GetWidth(), picture.GetHeight()}};
		const std::optional<vec2> point = seen.PointOf(place);
		REQUIRE(point);
		return ImVec2(picture.Min.x + point->x, picture.Min.y + point->y);
	};
	stage.Click("Modelling/CubeGrid"); // On nothing: the crate that is selected has a mesh of the engine.
	stage.Drag(at({0.5f, 0, 1.5f}), at({2.5f, 0, 2.5f}));
	stage.Press(ImGuiKey_E);
	stage.Press(ImGuiKey_E);
	stage.Press(ImGuiMod_Ctrl | ImGuiKey_Q);
	stage.Drag(at({1.25f, 1.25f, 3}), at({1.75f, 0.25f, 3})); // A door.
	stage.Press(ImGuiKey_Q);
	stage.Drag(at({0.25f, 2, 2.75f}), at({2.75f, 2, 1.25f}));
	stage.Press(ImGuiKey_Z); // One side of the roof goes up.
	stage.ClickAt(at({3, 2, 2}));
	stage.Press(ImGuiKey_E);
	stage.Press(ImGuiKey_E);
	stage.MoveTo(at({-1, 0, 3}));
	CHECK(Tests::CheckAgainstReference("WindowModelling", stage.Picture()) == "");
	CHECK(stage.Card->ErrorCount() == 0);
}

TEST_CASE("What the panels are made of looks as it was accepted")
{
	Tests::Stage stage;
	const Image image = DrawInterface(*stage.Card, {800, 460}, 1, ShowWidgets);
	CHECK(Tests::CheckAgainstReference("Widgets", image) == "");
	// On a finer screen all of it is larger, and just as sharp.
	const Image large = DrawInterface(*stage.Card, {1200, 690}, 1.5f, ShowWidgets);
	CHECK(Tests::CheckAgainstReference("WidgetsLarge", large) == "");
	CHECK(stage.Errors() == 0);
}

TEST_SUITE_END();
