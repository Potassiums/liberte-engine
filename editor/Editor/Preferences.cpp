#include "Editor/Preferences.h"

#include "Engine/Animation/Animation.h"
#include "Engine/Core/File.h"
#include "Engine/Core/Log.h"
#include "Engine/Interface/InterfaceComponents.h"
#include "Engine/Reflect/Value.h"

#include <algorithm>
#include <chrono>

namespace Engine::Editor
{

void Describe(StructBuilder<ViewportOverlays>& type)
{
	type.Name("ViewportOverlays");
	type.Field("Handles", &ViewportOverlays::Handles,
		{.Note = "The handles and outlines of what is selected, and icons for what has no surface"});
	type.Field("Grid", &ViewportOverlays::Grid);
	type.Field("Colliders", &ViewportOverlays::Colliders, {.Note = "Green for what is solid, yellow for triggers"});
	type.Field("NavigationGizmo", &ViewportOverlays::NavigationGizmo);
	type.Field("Compass", &ViewportOverlays::Compass);
	type.Field("CameraPreview", &ViewportOverlays::CameraPreview,
		{.Note = "In a corner of the viewport, what the selected camera sees"});
	type.Field("CameraPreviewWidth", &ViewportOverlays::CameraPreviewWidth,
		{.Note = "The share of the viewport's width it takes, as far as there is room. 0: the usual size",
			.Min = 0,
			.Max = 0.7}); // WidestCameraPreview, as it is written in a file.
	type.Field("CameraPreviewShape", &ViewportOverlays::CameraPreviewShape,
		{.Note = "Its width by its height, such as 1.33 for 4:3. 0: 16:9, as most screens",
			.Min = 0,
			.Max = ViewportOverlays::LongestCameraPreview});
	type.Field("FrameTime", &ViewportOverlays::FrameTime);
}

float ViewportOverlays::ShapeOfCameras() const
{
	return CameraPreviewShape > 0 ? CameraPreviewShape : Canvas::UsualSize.x / Canvas::UsualSize.y;
}

void Describe(EnumBuilder<EditMode>& type)
{
	type.Name("EditMode")
		.Value("Selection", EditMode::Selection, "One clicks on what is there and changes it")
		.Value("Modelling", EditMode::Modelling, "With the tools that make shapes");
}

void Describe(EnumBuilder<PlayMode>& type)
{
	type.Name("PlayMode")
		.Value("Viewport", PlayMode::Viewport, "As the game's camera sees it, and it gets the keys and the mouse")
		.Value("Simulate", PlayMode::Simulate, "The game goes on, but nobody plays: one flies around in it");
}

void Describe(EnumBuilder<WindowPage>& type)
{
	type.Name("WindowPage")
		.Value("General", WindowPage::General, "The Content Browser, the Output Log and the History")
		.Value("Shader", WindowPage::Shader, "The Shader Editor")
		.Value("Animation", WindowPage::Animation, "The Timeline, the Animation Graph and the State Machine")
		.Value("Interface", WindowPage::Interface, "What a game shows on the screen: menus, bars and texts")
		.Value("Effects", WindowPage::Effects, "VFX: effects made of particles");
}

void Describe(EnumBuilder<TextEditor>& type)
{
	type.Name("TextEditor")
		.Value("Automatic", TextEditor::Automatic, "What this computer has for .lua files, else one that is known")
		.Value("VisualStudioCode", TextEditor::VisualStudioCode)
		.Value("VisualStudio", TextEditor::VisualStudio)
		.Value("Rider", TextEditor::Rider)
		.Value("Other", TextEditor::Other, "The one that ScriptProgram names");
}

void Describe(StructBuilder<CanvasSettings>& type)
{
	type.Name("CanvasSettings");
	type.Field("Grid", &CanvasSettings::Grid);
	type.Field("Snap", &CanvasSettings::Snap, {.Note = "Nodes that are moved stop on the grid"});
	type.Field("Step", &CanvasSettings::Step,
		{.Note = "From one line of the grid to the next", .Unit = "points", .Min = 5, .Max = 100});
	type.Field("Minimap", &CanvasSettings::Minimap);
	type.Field("Side", &CanvasSettings::Side, {.Note = "The preview and the parameters beside the nodes"});
	type.Field("Code", &CanvasSettings::Code, {.Note = "The HLSL that is made of the nodes"});
}

void Describe(StructBuilder<InterfaceSettings>& type)
{
	type.Name("InterfaceSettings");
	type.Field("Snap", &InterfaceSettings::Snap, {.Note = "What is moved, pulled or drawn stops at what follows"});
	type.Field("SnapItems", &InterfaceSettings::SnapItems, {.Note = "Where it is in line with other items"});
	type.Field("SnapCanvas", &InterfaceSettings::SnapCanvas, {.Note = "At the edges and the middle of the Canvas"});
	type.Field("SnapGrid", &InterfaceSettings::SnapGrid, {.Note = "On a grid, where nothing else is near"});
	type.Field("GridStep", &InterfaceSettings::GridStep,
		{.Note = "From one line of that grid to the next, in units of the Canvas", .Min = 1, .Max = 1000});
}

void Describe(StructBuilder<EffectSettings>& type)
{
	type.Name("EffectSettings");
	type.Field("Side", &EffectSettings::Side, {.Note = "The values of what is chosen, beside the emitters"});
}

void Describe(StructBuilder<TimelineSettings>& type)
{
	type.Name("TimelineSettings");
	type.Field("Clips", &TimelineSettings::Clips, {.Note = "The list of clips at the left"});
	type.Field("Side", &TimelineSettings::Side, {.Note = "The character and the numbers of the joint at the right"});
	type.Field("Snap", &TimelineSettings::Snap, {.Note = "Keys that are moved stop at what the three say"});
	type.Field("SnapFrames", &TimelineSettings::SnapFrames, {.Note = "Whole frames"});
	type.Field("SnapKeys", &TimelineSettings::SnapKeys, {.Note = "The times of other keys"});
	type.Field("SnapValues", &TimelineSettings::SnapValues, {.Note = "The values of the keys beside them"});
	type.Field("Keys", &TimelineSettings::Keys,
		{.Note = "How high the keys above the curves are", .Unit = "points", .Min = 60});
}

void Describe(StructBuilder<GraphSettings>& type)
{
	type.Name("GraphSettings");
	type.Field("GraphSide", &GraphSettings::GraphSide,
		{.Note = "The character and what can be set of a node, beside the Animation Graph"});
	type.Field("StatesSide", &GraphSettings::StatesSide,
		{.Note = "The same for a state or a transition, beside the State Machine"});
	type.Field("Parameters", &GraphSettings::Parameters, {.Note = "The box with the parameters is unfolded"});
}

void Describe(StructBuilder<WindowPlace>& type)
{
	type.Name("WindowPlace");
	type.Field("X", &WindowPlace::X);
	type.Field("Y", &WindowPlace::Y);
	type.Field("Width", &WindowPlace::Width, {.Min = 0});
	type.Field("Height", &WindowPlace::Height, {.Min = 0});
	type.Field("IsMaximized", &WindowPlace::IsMaximized);
}

void Describe(StructBuilder<FolderMark>& type)
{
	type.Name("FolderMark");
	type.Field("Folder", &FolderMark::Folder, {.Note = "From the project's folder"});
	type.Field("Icon", &FolderMark::Icon);
	type.Field("Color", &FolderMark::Color, {.Note = "#c86432. Empty: grey"});
}

void Describe(StructBuilder<KnownProject>& type)
{
	type.Name("KnownProject");
	type.Field("Folder", &KnownProject::Folder, {.Note = "Its whole path"});
	type.Field("Name", &KnownProject::Name);
	type.Field("LastScene", &KnownProject::LastScene, {.Note = "From its folder"});
	type.Field("Opened", &KnownProject::Opened, {.Note = "The last time, in seconds since 1970", .Min = 0});
	type.Field("Marks", &KnownProject::Marks, {.Note = "How its folders look in the Content Browser"});
	type.Field("Favorites", &KnownProject::Favorites, {.AssetKind = AnyAssetKind});
	type.Field("RecentAssets", &KnownProject::RecentAssets, {.AssetKind = AnyAssetKind});
}

void Describe(StructBuilder<LockedClip>& type)
{
	type.Name("LockedClip");
	type.Field("Folder", &LockedClip::Folder, {.Note = "Of its project, the whole path"});
	type.Field("Clip", &LockedClip::Clip, {.AssetKind = Animation::s_AssetKind});
}

void Describe(StructBuilder<Preferences>& type)
{
	type.Name("Preferences");
	type.Field("InterfaceSize", &Preferences::InterfaceSize,
		{.Note = "How large the interface is, times what fits the screen", .Min = 0.5, .Max = 3});
	type.Field("Mode", &Preferences::Mode, {.Note = "What the window is set up for"});
	type.Field("Tool", &Preferences::Tool, {.Note = "What the handles in the viewport do"});
	type.Field("Axes", &Preferences::Axes, {.Note = "Which way they point"});
	type.Field("Pivot", &Preferences::Pivot, {.Note = "What several items are turned and scaled around"});
	type.Field("Snapping", &Preferences::Snapping);
	type.Field("AllLighting", &Preferences::AllLighting);
	type.Field("FlightSpeed", &Preferences::FlightSpeed,
		{.Note = "How fast one flies through the scene",
			.Unit = "m/s",
			.Min = Preferences::SlowestFlight,
			.Max = Preferences::FastestFlight});
	type.Field("Overlays", &Preferences::Overlays);
	type.Field("Play", &Preferences::Play);
	type.Field("MutesGames", &Preferences::MutesGames,
		{.Note = "Games that are played in the editor are not heard. A sound that is listened to is"});
	type.Field("ScriptEditor", &Preferences::ScriptEditor, {.Note = "The program that scripts are opened in"});
	type.Field("ScriptProgram", &Preferences::ScriptProgram,
		{.Note = "The whole path of a program. It counts if ScriptEditor is Other"});
	type.Field("TileSize", &Preferences::TileSize,
		{.Note = "Of the pictures in the Content Browser", .Unit = "points", .Min = 48, .Max = 256});
	type.Field("HasTiles", &Preferences::HasTiles, {.Note = "Pictures in the Content Browser, not a list"});
	type.Field("FoldersWidth", &Preferences::FoldersWidth,
		{.Note = "Of the tree in the Content Browser", .Unit = "points", .Min = 80, .Max = 800});
	type.Field("NamesWidth", &Preferences::NamesWidth,
		{.Note = "The share that the names of properties take of their panel", .Min = 0.15, .Max = 0.8});
	type.Field("Page", &Preferences::Page, {.Note = "What lies below the viewport"});
	type.Field("Canvas", &Preferences::Canvas, {.Note = "Of every canvas with nodes or states on it"});
	type.Field("Interface", &Preferences::Interface);
	type.Field("Effects", &Preferences::Effects);
	type.Field("Timeline", &Preferences::Timeline);
	type.Field("Graph", &Preferences::Graph);
	type.Field("Window", &Preferences::Window);
	type.Field("Layout", &Preferences::Layout, {.Note = "Where the panels are. Empty: as they come"});
	type.Field("Projects", &Preferences::Projects, {.Note = "The one that was open last first"});
	type.Field("LockedClips", &Preferences::LockedClips,
		{.Note = "Those in models' files that the Timeline changes nothing of"});
}

KnownProject& Preferences::Remember(const std::filesystem::path& folder, const std::string& name)
{
	const std::string path = PathToUtf8(folder);
	const auto found = std::ranges::find(Projects, path, &KnownProject::Folder);
	KnownProject project = found == Projects.end() ? KnownProject{.Folder = path} : std::move(*found);
	project.Name = name;
	project.Opened =
		std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
	if (found != Projects.end())
		Projects.erase(found);
	Projects.insert(Projects.begin(), std::move(project));
	if (Projects.size() > MostProjects)
		Projects.resize(MostProjects);
	return Projects.front();
}

// Without the fields that its type does not have.
static Json OnlyKnown(const Type& type, const Json& value)
{
	if (type.Kind == TypeKind::List && value.IsArray())
	{
		Json out = Json::MakeArray();
		for (const Json& one : value.AsArray())
			out.Append(OnlyKnown(*type.Element, one));
		return out;
	}
	if (type.Kind != TypeKind::Struct || !value.IsObject())
		return value;
	Json out = Json::MakeObject();
	for (const Json::Member& member : value.AsObject())
		if (const Field* field = type.FindField(member.Name))
			out.Set(member.Name, OnlyKnown(*field->ValueType, member.Value));
	return out;
}

Preferences LoadPreferences(const std::filesystem::path& path)
{
	Preferences preferences;
	std::error_code code;
	if (path.empty() || !std::filesystem::exists(path, code))
		return preferences;
	const Result<Json> json = ReadJsonFile(path);
	if (!json)
	{
		Log::Warning(
			"Editor", "Your settings could not be read, so they are as they come. {}", json.GetError().Describe());
		return preferences;
	}
	if (!json->IsObject())
		return preferences;
	// One by one, so that a single one that is wrong does not take the others with it. Those that this editor does not
	// know, because it is older or newer than the one that wrote them, are nothing the user has to hear of.
	const Type& type = TypeOf<Preferences>();
	const auto set = [&](const std::string& name, const Json& value)
	{
		if (const Result<void> good = SetFields(type, &preferences, Json::MakeObject({{name, value}}), "Preferences");
			!good)
			Log::Warning("Editor", "One of your settings was left out: {}", good.GetError().Describe());
	};
	for (const Json::Member& member : json->AsObject())
	{
		const Field* field = type.FindField(member.Name);
		if (!field)
			continue;
		if (member.Name == "Projects" && member.Value.IsArray())
		{
			for (const Json& one : member.Value.AsArray())
			{
				Result<KnownProject> project =
					FromJson<KnownProject>(OnlyKnown(TypeOf<KnownProject>(), one), "Projects");
				if (project)
					preferences.Projects.push_back(project.Take());
				else
					Log::Warning(
						"Editor", "One of the projects you had open was left out: {}", project.GetError().Describe());
			}
			continue;
		}
		if (field->ValueType->Kind != TypeKind::Struct || !member.Value.IsObject())
			set(member.Name, member.Value);
		else // Those that belong together, such as all of one page.
			for (const Json::Member& part : member.Value.AsObject())
				if (field->ValueType->FindField(part.Name))
					set(member.Name + "." + part.Name, part.Value);
	}
	return preferences;
}

Result<void> SavePreferences(const std::filesystem::path& path, const Preferences& preferences)
{
	return WriteJsonFile(path, ToJson(preferences));
}

} // namespace Engine::Editor
