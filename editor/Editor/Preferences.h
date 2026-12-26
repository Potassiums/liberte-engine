#pragma once
// What one person has set for themself in the editor, and what it remembers from one day to the next. It belongs to no
// project, and nothing in it changes what a game is.
#include "Editor/View/Gizmo.h"

#include <filesystem>
#include <string>
#include <vector>

namespace Engine::Editor
{

struct ViewportOverlays // What lies over the picture of the scene.
{
	bool Handles = true; // With the outlines of what is selected and the icons of what has no surface.
	bool Grid = true;
	bool Colliders = false;
	bool NavigationGizmo = true;
	bool Compass = true;
	bool CameraPreview = true;
	float CameraPreviewWidth = 0; // The share of the viewport's width that somebody dragged it to. 0: nobody did.
	float CameraPreviewShape = 0; // Its width by its height, also dragged. 0: 16:9, as most screens.
	bool FrameTime = false;

	static constexpr float WidestCameraPreview = 0.7f, LongestCameraPreview = 100;
	float ShapeOfCameras() const; // Width by height, for all that shows what a camera sees.
};
void Describe(StructBuilder<ViewportOverlays>& type);

enum class EditMode : uint8_t
{
	Selection, // One clicks on what is there and changes it.
	Modelling, // With the tools that make shapes.
};
void Describe(EnumBuilder<EditMode>& type);

enum class PlayMode : uint8_t
{
	Viewport, // As the game's camera sees it, and it gets the keys and the mouse.
	Simulate, // From where the editor looks: the game goes on, but nobody plays.
};
void Describe(EnumBuilder<PlayMode>& type);

enum class WindowPage : uint8_t // What lies below the viewport.
{
	General, // The Content Browser, the Output Log and the History.
	Shader,
	Animation,
	Interface,
	Effects,
	Count
};
void Describe(EnumBuilder<WindowPage>& type);

enum class TextEditor : uint8_t // The program that scripts are opened in.
{
	Automatic, // What the computer has for them, else one that is known.
	VisualStudioCode,
	VisualStudio,
	Rider,
	Other, // Preferences::ScriptProgram.
};
void Describe(EnumBuilder<TextEditor>& type);

struct CanvasSettings // Of every canvas with nodes or states on it.
{
	bool Grid = true;
	bool Snap = false;
	float Step = 20; // From one line of the grid to the next, in points.
	bool Minimap = true;
	bool Side = true; // The preview and the parameters.
	bool Code = false;
};
void Describe(StructBuilder<CanvasSettings>& type);

struct InterfaceSettings // Of the page on which a game's interface is made.
{
	bool Snap = true;       // What is moved, pulled or drawn stops at these:
	bool SnapItems = true;  // the edges and middles of what lies there,
	bool SnapCanvas = true; // those of the Canvases,
	bool SnapGrid = false;  // and lines that are so many units apart.
	float GridStep = 8;
};
void Describe(StructBuilder<InterfaceSettings>& type);

struct EffectSettings
{
	bool Side = true; // The values of what is chosen.
};
void Describe(StructBuilder<EffectSettings>& type);

struct TimelineSettings
{
	bool Clips = true; // The list of them at the left.
	bool Side = true;  // The character and the numbers of the joint at the right.
	bool Snap = true;
	bool SnapFrames = true;
	bool SnapKeys = true;
	bool SnapValues = true;
	float Keys = 150; // How high the keys above the curves are, in points.
};
void Describe(StructBuilder<TimelineSettings>& type);

struct GraphSettings // Of the Animation Graph and the State Machine.
{
	bool GraphSide = true; // The character and what can be set of the part that is chosen.
	bool StatesSide = true;
	bool Parameters = true; // They are unfolded.
};
void Describe(StructBuilder<GraphSettings>& type);

struct WindowPlace // Of the editor's window, in the units of the screen.
{
	int X = 0;
	int Y = 0;
	int Width = 0; // 0: it was never open.
	int Height = 0;
	bool IsMaximized = true;
};
void Describe(StructBuilder<WindowPlace>& type);

struct FolderMark // How a folder looks in the Content Browser.
{
	std::string Folder; // From the project's folder.
	std::string Icon;
	std::string Color; // "#c86432". Empty: grey.
};
void Describe(StructBuilder<FolderMark>& type);

struct KnownProject
{
	std::string Folder; // Its whole path.
	std::string Name;
	std::string LastScene; // From its folder.
	int64_t Opened = 0;    // The last time, in seconds since 1970. 0: before that was kept.
	std::vector<FolderMark> Marks;
	std::vector<AssetId> Favorites;
	std::vector<AssetId> RecentAssets; // The last one first.
};
void Describe(StructBuilder<KnownProject>& type);

// A clip in a model's file, which has no place to say so as an .animation has.
struct LockedClip
{
	std::string Folder; // Of its project. Copies of a project have the same clips.
	AssetId Clip;

	bool operator==(const LockedClip&) const = default;
};
void Describe(StructBuilder<LockedClip>& type);

struct Preferences
{
	static constexpr float SlowestFlight = 0.2f, FastestFlight = 500;
	static constexpr size_t MostProjects = 20, MostRecentAssets = 30;

	float InterfaceSize = 1;
	EditMode Mode = EditMode::Selection;
	GizmoTool Tool = GizmoTool::Select;
	GizmoAxes Axes = GizmoAxes::Global;
	GizmoPivot Pivot = GizmoPivot::Median;
	GizmoSnapping Snapping;
	float FlightSpeed = 6;
	ViewportOverlays Overlays;
	PlayMode Play = PlayMode::Viewport;
	bool MutesGames = false;
	TextEditor ScriptEditor = TextEditor::Automatic;
	std::string ScriptProgram; // Its whole path, for TextEditor::Other.
	float TileSize = 96;
	bool HasTiles = true; // In the Content Browser; else a list.
	float FoldersWidth = 220;
	bool AllLighting = false; // In the panel Lighting; else the few settings that matter most.
	float NamesWidth = 0.4f;  // The share that the names of properties take of their panel.
	WindowPage Page = WindowPage::General;
	CanvasSettings Canvas;
	InterfaceSettings Interface;
	EffectSettings Effects;
	TimelineSettings Timeline;
	GraphSettings Graph;
	WindowPlace Window;
	std::string Layout;                 // Where the panels are, as Dear ImGui writes it. Empty: as they come.
	std::vector<KnownProject> Projects; // The one that was open last first.
	std::vector<LockedClip> LockedClips;

	// The one in this folder, which is opened now and becomes the first. It is added if it is not there.
	KnownProject& Remember(const std::filesystem::path& folder, const std::string& name);
};
void Describe(StructBuilder<Preferences>& type);

// Those of nobody if there is no such file. What cannot be understood in it is said in the log and left out, because
// nobody should be kept from their work by it.
Preferences LoadPreferences(const std::filesystem::path& path);
Result<void> SavePreferences(const std::filesystem::path& path, const Preferences& preferences);

} // namespace Engine::Editor
