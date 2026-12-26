#include "Editor/Commands/InterfaceCommands.h"

#include "Editor/Commands/Names.h"
#include "Editor/GameInterface/CanvasLinks.h"
#include "Editor/GameInterface/CanvasPaper.h"
#include "Editor/GameInterface/InterfaceMap.h"
#include "Editor/Session.h"
#include "Engine/Assets/BuiltIn.h"
#include "Engine/Assets/Texture.h"
#include "Engine/Math/Color.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace Engine::Editor
{

namespace
{

enum class InterfacePart : uint8_t
{
	Canvas,
	Box,
	Panel,
	Picture,
	Text,
	Button,
	Bar,
	Row,
	Column,
	Folder,
};
void Describe(EnumBuilder<InterfacePart>& type)
{
	type.Name("InterfacePart");
	type.Value("Canvas", InterfacePart::Canvas, "What all others lie in: a menu, or what is seen while one plays");
	type.Value("Box", InterfacePart::Box, "Nothing but a rectangle, to hold others");
	type.Value("Panel", InterfacePart::Panel, "A plain area with round corners");
	type.Value("Picture", InterfacePart::Picture, "Shows a texture");
	type.Value("Text", InterfacePart::Text);
	type.Value("Button", InterfacePart::Button, "An area that can be clicked, with a text in it");
	type.Value("Bar", InterfacePart::Bar,
		"For health or loading: a dark area, and in it one called Fill. Scripts set how much of that is seen: "
		"bar:Find(\"Fill\").Picture.Part = 0.5");
	type.Value("Row", InterfacePart::Row, "Puts what is in it side by side");
	type.Value("Column", InterfacePart::Column, "Puts what is in it one below the other");
	type.Value("Folder", InterfacePart::Folder,
		"Keeps Canvases together on the editor's Interface page, where they are made. The game does not care");
}

struct CreateArguments
{
	InterfacePart Kind = InterfacePart::Panel;
	EntityId Parent;
	int Index = -1;
	std::string Name;
	Json Low;
	Json Size;
	Json Anchor;
	std::string Text;
	AssetId Texture;
};
void Describe(StructBuilder<CreateArguments>& type)
{
	type.Name("CreateArguments");
	type.Field("Kind", &CreateArguments::Kind, {.IsRequired = true});
	type.Field("Parent", &CreateArguments::Parent,
		{.Note = "The Canvas or the Box it lies in. Null: the first Canvas of the scene, which is made if there is "
				 "none. A Canvas and a Folder go into a Folder or to the top"});
	type.Field("Index", &CreateArguments::Index,
		{.Note = "Its place among its siblings, from 0. Later ones cover earlier ones. -1: at the end", .Min = -1});
	type.Field("Name", &CreateArguments::Name, {.Note = "Empty: a free one like \"Button 2\""});
	type.Field("Low", &CreateArguments::Low,
		{.Note = "[x, y] of its upper left corner in what it lies in, in units of the Canvas. Null: in the middle. In "
				 "a Stack it does not count. Of a Canvas: where it lies on the Interface page. Null: beside the "
				 "others"});
	type.Field("Size", &CreateArguments::Size,
		{.Note = "[width, height] in units. Null: what is usual, for a Text as large as it is, for a Picture as large "
				 "as its texture. Of a Canvas: its own Size"});
	type.Field("Anchor", &CreateArguments::Anchor,
		{.Note = "What it holds on to when the screen has another shape, as Box.Anchor. Null: what is nearest, or both "
				 "sides if it reaches from one to the other"});
	type.Field("Text", &CreateArguments::Text, {.Note = "Of a Text or a Button"});
	type.Field("Texture", &CreateArguments::Texture, {.Note = "Of a Picture", .AssetKind = "Texture"});
}

struct BoxPlacement
{
	EntityId Entity;
	Json Low, Size;
};
void Describe(StructBuilder<BoxPlacement>& type)
{
	type.Name("BoxPlacement");
	type.Field("Entity", &BoxPlacement::Entity, {.IsRequired = true});
	type.Field("Low", &BoxPlacement::Low,
		{.Note = "[x, y] of its upper left corner before it is turned. Of a Canvas: on the Interface page"});
	type.Field("Size", &BoxPlacement::Size, {.Note = "[width, height]. Of a Canvas: its own Size"});
}

struct PlaceArguments
{
	std::vector<BoxPlacement> Entities;
	bool OnCanvas = false;
};
void Describe(StructBuilder<PlaceArguments>& type)
{
	type.Name("PlaceArguments");
	type.Field("Entities", &PlaceArguments::Entities,
		{.Note = "Each with what is to change; what is left out or null stays as it is", .IsRequired = true});
	type.Field("OnCanvas", &PlaceArguments::OnCanvas,
		{.Note = "True: Low is measured from the corner of the Canvas. False: from that of the Box around it"});
}

struct AnchorArguments
{
	std::vector<EntityId> Entities;
	BoxAnchor Anchor = BoxAnchor::TopLeft;
	bool KeepPlace = true;
};
void Describe(StructBuilder<AnchorArguments>& type)
{
	type.Name("AnchorArguments");
	type.Field("Entities", &AnchorArguments::Entities, {.IsRequired = true});
	type.Field("Anchor", &AnchorArguments::Anchor, {.IsRequired = true});
	type.Field("KeepPlace", &AnchorArguments::KeepPlace,
		{.Note = "True: it stays where it is on a screen of the Canvas's own Size. False: it goes right to that edge, "
				 "corner or middle; stretched, it fills all there is"});
}

enum class BoxAlign : uint8_t
{
	Left,
	MiddleX,
	Right,
	Top,
	MiddleY,
	Bottom,
	SpreadX,
	SpreadY,
};
void Describe(EnumBuilder<BoxAlign>& type)
{
	type.Name("BoxAlign").Value("Left", BoxAlign::Left).Value("MiddleX", BoxAlign::MiddleX);
	type.Value("Right", BoxAlign::Right).Value("Top", BoxAlign::Top).Value("MiddleY", BoxAlign::MiddleY);
	type.Value("Bottom", BoxAlign::Bottom);
	type.Value("SpreadX", BoxAlign::SpreadX, "The same room between them from left to right, for three or more");
	type.Value("SpreadY", BoxAlign::SpreadY);
}

struct AlignArguments
{
	std::vector<EntityId> Entities;
	BoxAlign To = BoxAlign::Left;
};
void Describe(StructBuilder<AlignArguments>& type)
{
	type.Name("AlignArguments");
	type.Field("Entities", &AlignArguments::Entities, {.IsRequired = true});
	type.Field("To", &AlignArguments::To, {.IsRequired = true});
}

struct WrapArguments
{
	std::vector<EntityId> Entities;
	InterfacePart Kind = InterfacePart::Box;
	std::string Name;
};
void Describe(StructBuilder<WrapArguments>& type)
{
	type.Name("WrapArguments");
	type.Field("Entities", &WrapArguments::Entities, {.IsRequired = true});
	type.Field("Kind", &WrapArguments::Kind,
		{.Note = "Box: they stay where they are. Panel: the same, with an area behind them. Row and Column: they are "
				 "put into a line, in the order in which they lie now. Folder: for Canvases and other Folders"});
	type.Field("Name", &WrapArguments::Name, {.Note = "Empty: a free one"});
}

struct LinkArguments
{
	EntityId From, To, By;
	Json Opens;
	int Index = -1;
};
void Describe(StructBuilder<LinkArguments>& type)
{
	type.Name("LinkArguments");
	type.Field("From", &LinkArguments::From, {.Note = "The Canvas that leads there", .IsRequired = true});
	type.Field("To", &LinkArguments::To,
		{.Note =
				"The Canvas that is opened. A new link makes it one that is hidden until then, unless it leads to From "
				"itself, and a menu, unless there is something on it already but no Button. Its Purpose comes first: a "
				"MainMenu that a PauseMenu leads to is still shown when the game begins. Null, with an Index: as it "
				"is"});
	type.Field("By", &LinkArguments::By,
		{.Note = "What is clicked for that, somewhere on From. It gets a Button if it has none. Null: as it is, and in "
				 "a new link nothing yet"});
	type.Field("Opens", &LinkArguments::Opens,
		{.Note = "InItsPlace (From is hidden meanwhile; a new link does that) or OnTop. Null: as it is"});
	type.Field("Index", &LinkArguments::Index,
		{.Note = "Which of the Links of From is changed, from 0. -1: a new one", .Min = -1});
}

struct UnlinkArguments
{
	EntityId From;
	int Index = 0;
};
void Describe(StructBuilder<UnlinkArguments>& type)
{
	type.Name("UnlinkArguments");
	type.Field("From", &UnlinkArguments::From, {.IsRequired = true});
	type.Field("Index", &UnlinkArguments::Index, {.Note = "Which of its Links, from 0", .Min = 0, .IsRequired = true});
}

struct UseArguments
{
	std::vector<EntityId> Canvases;
	CanvasPurpose For = CanvasPurpose::NotSet;
};
void Describe(StructBuilder<UseArguments>& type)
{
	type.Name("UseArguments");
	type.Field("Canvases", &UseArguments::Canvases, {.IsRequired = true});
	type.Field("For", &UseArguments::For, {.IsRequired = true});
}

struct ReadArguments
{
	EntityId Canvas;
	int Width = 0;
	int Height = 0;
};
void Describe(StructBuilder<ReadArguments>& type)
{
	type.Name("ReadArguments");
	type.Field("Canvas", &ReadArguments::Canvas, {.Note = "Null: all that are shown"});
	type.Field("Width", &ReadArguments::Width,
		{.Note = "Of the picture it is laid out for. 0: as large as the game's own",
			.Unit = "pixels",
			.Min = 0,
			.Max = 16384});
	type.Field("Height", &ReadArguments::Height, {.Unit = "pixels", .Min = 0, .Max = 16384});
}

// --- helpers ---

TextBook& TextsOf(const EditContext& edit)
{
	return edit.Assets().Kept<TextBook>();
}

Result<vec2> ReadPair(const Json& json, const std::string& name)
{
	Result<vec2> value = FromJson<vec2>(json, name);
	if (value && !(std::isfinite(value->x) && std::isfinite(value->y)))
		return Error{name + " has to be two numbers"};
	return value;
}

Result<Entity> FindBox(const EditContext& edit, EntityId id)
{
	const Result<Entity> entity = edit.Find(id);
	if (entity && !edit.Scene().Has<Box>(*entity))
		return Error{std::format("\"{}\" has no Box, so it lies nowhere on a screen", edit.Scene().NameOf(*entity))};
	if (entity && edit.Scene().Has<Canvas>(*entity))
		return Error{std::format("\"{}\" has a Canvas and is as large as the picture: its Box does not count",
			edit.Scene().NameOf(*entity))};
	return entity;
}

Result<std::vector<Entity>> FindBoxes(const EditContext& edit, const std::vector<EntityId>& ids)
{
	std::vector<Entity> boxes;
	for (const EntityId id : ids)
	{
		const Result<Entity> box = FindBox(edit, id);
		if (!box)
			return box.GetError();
		if (std::ranges::find(boxes, *box) == boxes.end())
			boxes.push_back(*box);
	}
	return boxes;
}

// Those that hold others come first when several are moved: where they are decides where the others are.
int DepthOf(const World& world, Entity entity)
{
	int depth = 0;
	for (Entity at = entity; at != Entity::None; at = world.ParentOf(at))
		depth++;
	return depth;
}

// Everything is made for a Canvas that is 1080 units high; on a smaller one, as for pixel art, it is smaller, but in
// whole units, which are its pixels.
float UnitsOn(vec2 canvas, float size)
{
	return std::max(std::round(size * canvas.y / Canvas::UsualSize.y), 1.0f);
}

// A colour as programs for pictures write it.
vec4 Rgb(uint32_t hex, float opacity = 1)
{
	const vec3 screen(float(hex >> 16 & 255), float(hex >> 8 & 255), float(hex & 255));
	return vec4(FromSrgb(screen / 255.0f), opacity);
}

// --- making something ---

struct Made
{
	vec2 Size{0.0f};
	BoxFit Fits = BoxFit::Nothing;
};

class Maker
{
public:
	Maker(EditContext& edit, const CreateArguments& arguments, vec2 canvas)
		: m_Edit(edit),
		  m_Arguments(arguments),
		  m_Canvas(canvas)
	{
	}

	Result<Made> Fill(Entity entity)
	{
		Made made;
		switch (m_Arguments.Kind)
		{
		case InterfacePart::Canvas:
		case InterfacePart::Folder:
			break;
		case InterfacePart::Box:
			made.Size = Units({300, 200});
			break;
		case InterfacePart::Panel:
			made.Size = Units({480, 320});
			m_Edit.SetComponent(entity, Picture{.Color = Rgb(0x1b2430, 0.92f), .Radius = Units(16)});
			break;
		case InterfacePart::Picture:
		{
			Picture picture{.Texture = m_Arguments.Texture};
			made.Size = Units({160, 160});
			if (picture.Texture)
			{
				const Result<std::shared_ptr<const Texture>> texture = m_Edit.Assets().Load<Texture>(picture.Texture);
				if (!texture)
					return texture.GetError();
				const std::vector<FrameShape> frames = ShapesOf(**texture);
				if (!frames.empty() && frames[0].Pixels.x > 0)
					made.Size = frames[0].Pixels;
			}
			m_Edit.SetComponent(entity, picture);
			break;
		}
		case InterfacePart::Text:
			m_Edit.SetComponent(
				entity, Label{.Text = TextOr("Text"), .Size = Letters(32), .Wraps = !m_Arguments.Size.IsNull()});
			made.Fits = BoxFit::Both;
			break;
		case InterfacePart::Button:
		{
			made.Size = Units({260, 68});
			m_Edit.SetComponent(entity, Picture{.Color = Rgb(0x2f6fb3),
											.Gradient = PictureGradient::Down,
											.SecondColor = Rgb(0x245a94),
											.Radius = Units(12)});
			m_Edit.SetComponent(entity, Button());
			const Result<Entity> text = m_Edit.Create("Label", entity);
			if (!text)
				return text.GetError();
			m_Edit.SetComponent(*text, Box{.Anchor = BoxAnchor::Everything});
			m_Edit.SetComponent(*text, Label{.Text = TextOr("Button"),
										   .Font = BuiltInFont("Inter SemiBold"),
										   .Size = Letters(28),
										   .Align = TextAlign::Middle,
										   .Place = TextPlace::Middle});
			break;
		}
		case InterfacePart::Bar:
		{
			made.Size = Units({400, 32});
			m_Edit.SetComponent(entity, Picture{.Color = Rgb(0x0a0e13, 0.8f), .Radius = Units(16)});
			const Result<Entity> fill = m_Edit.Create("Fill", entity);
			if (!fill)
				return fill.GetError();
			const float edge = Units(4);
			m_Edit.SetComponent(
				*fill, Box{.Anchor = BoxAnchor::Everything, .Left = edge, .Top = edge, .Right = edge, .Bottom = edge});
			m_Edit.SetComponent(*fill, Picture{.Color = Rgb(0xc0392b), .Radius = Units(12), .Part = 0.75f});
			break;
		}
		case InterfacePart::Row:
		case InterfacePart::Column:
		{
			const bool isRow = m_Arguments.Kind == InterfacePart::Row;
			made.Size = Units(isRow ? vec2(600, 80) : vec2(300, 400));
			m_Edit.SetComponent(entity, Stack{.Direction = isRow ? StackDirection::Row : StackDirection::Column,
											.Gap = Units(16),
											.Align = isRow ? StackAlign::Middle : StackAlign::Stretched});
			break;
		}
		}
		return made;
	}

private:
	float Units(float size) const { return UnitsOn(m_Canvas, size); }
	vec2 Units(vec2 size) const { return {Units(size.x), Units(size.y)}; }
	float Letters(float size) const { return std::max(Units(size), 8.0f); }
	std::string TextOr(const char* usual) const { return m_Arguments.Text.empty() ? usual : m_Arguments.Text; }

	EditContext& m_Edit;
	const CreateArguments& m_Arguments;
	vec2 m_Canvas;
};

Result<vec2> ReadCanvasSize(const Json& json, const std::string& name)
{
	const Result<vec2> size = ReadPair(json, name);
	if (size && (std::min(size->x, size->y) < 16 || std::max(size->x, size->y) > 16384))
		return Error{"the Size of a Canvas has to be from 16 to 16384 units"};
	return size;
}

// Not as far as a file may say, so that there is still room beside it.
Result<vec2> ReadCanvasPlace(const Json& json, const std::string& name)
{
	const Result<vec2> low = ReadPair(json, name);
	if (low && std::max(std::abs(low->x), std::abs(low->y)) > 1e6f)
		return Error{"a Canvas lies at most a million units away from the middle of the paper"};
	return low;
}

// Where Canvases stand that nobody placed depends on the others, so before one of those is moved they get the place
// they have.
void Settle(EditContext& edit)
{
	for (const CanvasSpot& spot : SpotsOnPaper(edit.Scene()))
		if (const Canvas* canvas = edit.Scene().TryGet<Canvas>(spot.Top); canvas && !spot.IsPlaced)
		{
			Canvas placed = *canvas;
			placed.Place = spot.Corner;
			placed.IsPlaced = true;
			edit.SetComponent(spot.Top, placed);
		}
}

// A Canvas or a Folder.
Result<Json> CreateOnPaper(EditContext& edit, const CreateArguments& arguments, bool isInPrefab)
{
	const bool isFolder = arguments.Kind == InterfacePart::Folder;
	const std::string kind = isFolder ? "Folder" : "Canvas";
	if (isInPrefab)
		return Error{
			std::format("a {} goes to the top, and a prefab begins with one item only: close the prefab first", kind)};
	const World& world = edit.Scene();
	Entity folder = Entity::None;
	if (arguments.Parent)
	{
		const Result<Entity> parent = edit.Find(arguments.Parent);
		if (!parent)
			return parent.GetError();
		if (!InterfaceParts(world).IsFolder(*parent))
			return Error{std::format("a {} goes into a Folder or to the top, and \"{}\" is no Folder. Leave out Parent",
				kind, world.NameOf(*parent))};
		folder = *parent;
	}
	Canvas canvas{.IsPlaced = true};
	if (!arguments.Size.IsNull() && !isFolder)
	{
		const Result<vec2> size = ReadCanvasSize(arguments.Size, "Interface.Create.Size");
		if (!size)
			return size.GetError();
		canvas.Size = *size;
	}
	canvas.Place = FreeSpot(world, canvas.Size, folder);
	if (!arguments.Low.IsNull())
	{
		const Result<vec2> low = ReadCanvasPlace(arguments.Low, "Interface.Create.Low");
		if (!low)
			return low.GetError();
		canvas.Place = *low;
	}
	if (!isFolder)
		Settle(edit);
	const Result<Entity> entity = edit.Create(arguments.Name.empty() ? FreeName(world, kind) : arguments.Name, folder,
		arguments.Index < 0 ? World::AtEnd : static_cast<size_t>(arguments.Index));
	if (!entity)
		return entity.GetError();
	if (isFolder)
	{
		edit.SetComponent(*entity, CanvasFolder());
		return Json::MakeObject({{"Entity", world.IdOf(*entity).ToText()}, {"Canvas", Json()}});
	}
	edit.SetComponent(*entity, canvas);
	const std::string id = world.IdOf(*entity).ToText();
	return Json::MakeObject({{"Entity", id}, {"Canvas", id}});
}

// Where new things go if nobody says it: the first Canvas, or, in a prefab that has none, what it begins with.
Result<Entity> UsualParent(EditContext& edit, bool isInPrefab)
{
	const World& world = edit.Scene();
	for (const World::OutlineEntry& entry : world.Outline())
		if (world.Has<Canvas>(entry.At))
			return entry.At;
	if (isInPrefab)
		return world.ChildrenOf(Entity::None).at(0);
	const Result<Entity> made = edit.Create(FreeName(world, "Canvas"));
	if (made)
		edit.SetComponent(*made, Canvas());
	return made;
}

Result<Json> Create(EditContext& edit, const CreateArguments& arguments, bool isInPrefab)
{
	if (arguments.Kind == InterfacePart::Canvas || arguments.Kind == InterfacePart::Folder)
		return CreateOnPaper(edit, arguments, isInPrefab);
	const World& world = edit.Scene();
	const Result<Entity> parent = arguments.Parent ? edit.Find(arguments.Parent) : UsualParent(edit, isInPrefab);
	if (!parent)
		return parent.GetError();
	const std::string kind = ToJson(arguments.Kind).AsString();
	const Result<Entity> entity = edit.Create(arguments.Name.empty() ? FreeName(world, kind) : arguments.Name, *parent,
		arguments.Index < 0 ? World::AtEnd : static_cast<size_t>(arguments.Index));
	if (!entity)
		return entity.GetError();

	edit.SetComponent(*entity, Box());
	BoxRoom room = InterfaceMap(world, TextsOf(edit)).RoomOf(*entity);
	const Canvas* canvas = world.TryGet<Canvas>(room.Top);
	const Result<Made> made = Maker(edit, arguments, canvas ? canvas->Size : Canvas::UsualSize).Fill(*entity);
	if (!made)
		return made.GetError();
	Box box{.Size = made->Size, .Fits = made->Fits};
	if (!arguments.Size.IsNull())
	{
		const Result<vec2> size = ReadPair(arguments.Size, "Interface.Create.Size");
		if (!size)
			return size.GetError();
		if (size->x < 0 || size->y < 0)
			return Error{"a Box cannot be smaller than nothing"};
		box.Size = *size;
		box.Fits = arguments.Kind == InterfacePart::Text ? BoxFit::Height : BoxFit::Nothing;
	}
	edit.SetComponent(*entity, box);
	const vec2 size = InterfaceMap(world, TextsOf(edit)).Find(*entity)->Size; // Of a text it is known only now.
	vec2 low = glm::floor((room.Size - size) / 2.0f);
	if (!arguments.Low.IsNull())
	{
		const Result<vec2> read = ReadPair(arguments.Low, "Interface.Create.Low");
		if (!read)
			return read.GetError();
		low = *read;
	}
	box.Anchor = AnchorFor(room.Size, low, size);
	if (!arguments.Anchor.IsNull())
	{
		const Result<BoxAnchor> anchor = FromJson<BoxAnchor>(arguments.Anchor, "Interface.Create.Anchor");
		if (!anchor)
			return anchor.GetError();
		box.Anchor = *anchor;
	}
	if (!room.IsStack)
		edit.SetComponent(*entity, Placed(box, room.Size, low, size));
	return Json::MakeObject(
		{{"Entity", world.IdOf(*entity).ToText()}, {"Canvas", canvas ? Json(world.IdOf(room.Top).ToText()) : Json()}});
}

// --- where things lie ---

Result<void> PlaceCanvas(EditContext& edit, Entity entity, const BoxPlacement& placement)
{
	Canvas canvas = *edit.Scene().TryGet<Canvas>(entity);
	if (!placement.Low.IsNull())
	{
		const Result<vec2> low = ReadCanvasPlace(placement.Low, "Interface.Place.Entities.Low");
		if (!low)
			return low.GetError();
		canvas.Place = *low;
	}
	if (!placement.Size.IsNull())
	{
		const Result<vec2> size = ReadCanvasSize(placement.Size, "Interface.Place.Entities.Size");
		if (!size)
			return size.GetError();
		canvas.Size = *size;
	}
	edit.SetComponent(entity, canvas);
	return {};
}

Result<Json> Place(EditContext& edit, const PlaceArguments& arguments)
{
	const World& world = edit.Scene();
	std::vector<std::pair<Entity, const BoxPlacement*>> wanted;
	std::vector<Entity> canvases;
	for (const BoxPlacement& placement : arguments.Entities)
	{
		if (const Result<Entity> entity = edit.Find(placement.Entity); entity && world.Has<Canvas>(*entity))
		{
			if (canvases.empty())
				Settle(edit);
			if (std::ranges::find(canvases, *entity) != canvases.end())
				return Error{std::format("\"{}\" is named twice", world.NameOf(*entity))};
			canvases.push_back(*entity);
			if (const Result<void> good = PlaceCanvas(edit, *entity, placement); !good)
				return good.GetError();
			continue;
		}
		const Result<Entity> entity = FindBox(edit, placement.Entity);
		if (!entity)
			return entity.GetError();
		if (std::ranges::any_of(wanted, [&](const auto& one) { return one.first == *entity; }))
			return Error{std::format("\"{}\" is named twice", world.NameOf(*entity))};
		wanted.emplace_back(*entity, &placement);
	}
	std::ranges::stable_sort(wanted, {}, [&](const auto& one) { return DepthOf(world, one.first); });
	InterfaceMap map(world, TextsOf(edit));
	int mapped = wanted.empty() ? 0 : DepthOf(world, wanted.front().first);
	for (const auto& [entity, placement] : wanted)
	{
		// What lies beside it changes nothing about it, unless both are held by something that is as large as they are.
		const Entity parent = world.ParentOf(entity);
		const Box* around = parent == Entity::None ? nullptr : world.TryGet<Box>(parent);
		if (const int depth = DepthOf(world, entity); depth != mapped || (around && around->Fits != BoxFit::Nothing))
		{
			map = InterfaceMap(world, TextsOf(edit));
			mapped = depth;
		}
		const BoxRoom room = map.RoomOf(entity);
		const BoxPlace& now = *map.Find(entity);
		vec2 low = now.Low, size = now.Size;
		Box box = *world.TryGet<Box>(entity);
		if (!placement->Size.IsNull())
		{
			const Result<vec2> read = ReadPair(placement->Size, "Interface.Place.Entities.Size");
			if (!read)
				return read.GetError();
			if (read->x < 0 || read->y < 0)
				return Error{"a Box cannot be smaller than nothing"};
			// Whoever says how large it is does not want it to be as large as what is in it.
			const bool fitsWidth = FitsWidth(box.Fits) && std::abs(read->x - size.x) < 0.01f;
			const bool fitsHeight = FitsHeight(box.Fits) && std::abs(read->y - size.y) < 0.01f;
			box.Fits = fitsWidth && fitsHeight ? BoxFit::Both
					   : fitsWidth             ? BoxFit::Width
					   : fitsHeight            ? BoxFit::Height
											   : BoxFit::Nothing;
			size = *read;
		}
		if (!placement->Low.IsNull())
		{
			const Result<vec2> read = ReadPair(placement->Low, "Interface.Place.Entities.Low");
			if (!read)
				return read.GetError();
			if (room.IsStack)
				return Error{std::format("\"{}\" lies in the Stack of \"{}\", which decides where it is. "
										 "Entity.Reparent changes the order",
					world.NameOf(entity), world.NameOf(world.ParentOf(entity)))};
			low = *read;
			if (arguments.OnCanvas)
			{
				const std::optional<FlatPlace> back = room.Place.Inverse();
				if (!back)
					return Error{std::format("what \"{}\" lies in is scaled to nothing", world.NameOf(entity))};
				low = (*back)(low);
			}
		}
		if (room.IsStack)
		{
			// The Stack may show it larger than its Size. Only what is to be different is written, or a Box that grows
			// would take what it was given for its own and grow again.
			const int along = world.TryGet<Stack>(parent)->Direction == StackDirection::Row ? 0 : 1;
			for (int axis = 0; axis < 2; axis++)
				if (std::abs(size[axis] - now.Size[axis]) > 0.01f)
				{
					box.Size[axis] = size[axis];
					if (axis == along) // Whoever says how long it is does not want it to take what is left.
						box.Grow = 0;
				}
		}
		else
			box = Placed(box, room.Size, low, size);
		edit.SetComponent(entity, box);
	}
	return Json::MakeObject();
}

Result<Json> SetAnchor(EditContext& edit, const AnchorArguments& arguments)
{
	const Result<std::vector<Entity>> boxes = FindBoxes(edit, arguments.Entities);
	if (!boxes)
		return boxes.GetError();
	const World& world = edit.Scene();
	const InterfaceMap map(world, TextsOf(edit)); // None of them moves, so it stays true.
	for (const Entity entity : *boxes)
	{
		const BoxRoom room = map.RoomOf(entity);
		const BoxPlace& now = *map.Find(entity);
		Box box = *world.TryGet<Box>(entity);
		box.Anchor = arguments.Anchor;
		if (arguments.KeepPlace && !room.IsStack)
			box = Placed(box, room.Size, now.Low, now.Size);
		else if (!room.IsStack) // In a Stack it counts only once the Box is taken out of there.
		{
			const AnchorSides sides = SidesOf(box.Anchor);
			if (sides.IsStretchedX)
				box.Left = box.Right = 0;
			if (sides.IsStretchedY)
				box.Top = box.Bottom = 0;
			box.Position = vec2(0);
			box.Size = now.Size;
		}
		edit.SetComponent(entity, box);
	}
	return Json::MakeObject();
}

Result<Json> Align(EditContext& edit, const AlignArguments& arguments)
{
	const Result<std::vector<Entity>> boxes = FindBoxes(edit, arguments.Entities);
	if (!boxes)
		return boxes.GetError();
	if (boxes->empty())
		return Error{"Entities is empty"};
	const World& world = edit.Scene();
	InterfaceMap map(world, TextsOf(edit));
	struct One
	{
		Entity At;
		BoxSpot Spot;
		vec2 Room; // That it takes on the Canvas, which is less if what it lies in is scaled down.
	};
	std::vector<One> all;
	for (const Entity entity : *boxes)
	{
		if (map.RoomOf(entity).IsStack)
			return Error{std::format("\"{}\" lies in the Stack of \"{}\": its Align and Spread say where it is",
				world.NameOf(entity), world.NameOf(world.ParentOf(entity)))};
		if (map.RoomOf(entity).Top != map.RoomOf(boxes->front()).Top)
			return Error{"they lie on different Canvases"};
		const BoxSpot spot = *map.SpotOf(entity);
		const FlatPlace place = map.RoomOf(entity).Place;
		all.push_back({entity, spot, place.IsUpright() ? spot.Size * glm::abs(vec2(place.X.x, place.Y.y)) : spot.Size});
	}
	const bool spreads = arguments.To == BoxAlign::SpreadX || arguments.To == BoxAlign::SpreadY;
	const int axis = arguments.To <= BoxAlign::Right || arguments.To == BoxAlign::SpreadX ? 0 : 1;
	const float share = float(static_cast<int>(arguments.To) % 3) * 0.5f;
	if (all.size() == 1 && !spreads) // With what it lies in, and in the units of that.
	{
		const BoxRoom room = map.RoomOf(all[0].At);
		const BoxPlace& now = *map.Find(all[0].At);
		vec2 to = now.Low;
		to[axis] = (room.Size[axis] - now.Size[axis]) * share;
		edit.SetComponent(all[0].At, Placed(*world.TryGet<Box>(all[0].At), room.Size, to, now.Size));
		return Json::MakeObject();
	}
	float low = std::numeric_limits<float>::max(), high = std::numeric_limits<float>::lowest(), sum = 0;
	for (const One& one : all)
	{
		low = std::min(low, one.Spot.Low[axis]);
		high = std::max(high, one.Spot.Low[axis] + one.Room[axis]);
		sum += one.Room[axis];
	}
	if (spreads)
	{
		if (all.size() < 3)
			return Error{"it takes three or more to spread them"};
		std::ranges::stable_sort(all, {}, [&](const One& one) { return one.Spot.Low[axis] + one.Room[axis] / 2; });
		const float gap = (high - low - sum) / float(all.size() - 1);
		float at = low;
		for (One& one : all)
		{
			one.Spot.Low[axis] = at;
			at += one.Room[axis] + gap;
		}
	}
	else
		for (One& one : all)
			one.Spot.Low[axis] = low + (high - low - one.Room[axis]) * share;
	std::ranges::stable_sort(all, {}, [&](const One& one) { return DepthOf(world, one.At); });
	int mapped = DepthOf(world, all.front().At);
	for (const One& one : all)
	{
		if (const int depth = DepthOf(world, one.At); depth != mapped)
		{
			map = InterfaceMap(world, TextsOf(edit));
			mapped = depth;
		}
		edit.SetComponent(one.At, map.PutTo(one.At, one.Spot));
	}
	return Json::MakeObject();
}

// Canvases and folders, which stay where they are on the paper.
Result<Json> WrapInFolder(EditContext& edit, const WrapArguments& arguments, bool isInPrefab)
{
	const World& world = edit.Scene();
	const InterfaceParts parts(world);
	std::vector<Entity> inside;
	for (const EntityId id : arguments.Entities)
	{
		const Result<Entity> entity = edit.Find(id);
		if (!entity)
			return entity.GetError();
		if (!world.Has<Canvas>(*entity) && !parts.IsFolder(*entity))
			return Error{std::format("a Folder keeps Canvases, and \"{}\" is none", world.NameOf(*entity))};
		if (std::ranges::find(inside, *entity) == inside.end())
			inside.push_back(*entity);
	}
	if (inside.empty())
		return Error{"Entities is empty"};
	// What lies in one of the others goes along with that.
	const std::vector<Entity> all = inside;
	std::erase_if(inside, [&](Entity one)
		{ return std::ranges::any_of(all, [&](Entity other) { return other != one && world.IsInside(one, other); }); });
	Settle(edit); // They stay where they are.
	const Entity around = parts.FolderOf(inside.front());
	const auto isBeside = [&](Entity one) { return world.ParentOf(one) == around; };
	const bool areTogether = std::ranges::all_of(inside, isBeside);
	const Entity parent = areTogether ? around : Entity::None;
	int index = -1;
	if (areTogether)
		index = static_cast<int>(
			world.IndexOf(*std::ranges::min_element(inside, {}, [&](Entity one) { return world.IndexOf(one); })));
	const Result<Json> made = CreateOnPaper(edit,
		{.Kind = InterfacePart::Folder,
			.Parent = parent == Entity::None ? EntityId() : world.IdOf(parent),
			.Index = index,
			.Name = arguments.Name},
		isInPrefab);
	if (!made)
		return made.GetError();
	const Entity folder = world.Find(*EntityId::Parse(made->Find("Entity")->AsString()));
	std::unordered_map<Entity, size_t> order; // As they are in the scene.
	for (size_t i = 0; const World::OutlineEntry& entry : world.Outline())
		order[entry.At] = i++;
	std::ranges::sort(inside, {}, [&](Entity one) { return order[one]; });
	for (const Entity entity : inside)
		if (const Result<void> good = edit.Move(entity, folder); !good)
			return good.GetError();
	return made;
}

Result<Json> Wrap(EditContext& edit, const WrapArguments& arguments, bool isInPrefab)
{
	if (arguments.Kind == InterfacePart::Folder)
		return WrapInFolder(edit, arguments, isInPrefab);
	const bool isLine = arguments.Kind == InterfacePart::Row || arguments.Kind == InterfacePart::Column;
	if (!isLine && arguments.Kind != InterfacePart::Box && arguments.Kind != InterfacePart::Panel)
		return Error{"Interface.Wrap makes a Box, a Panel, a Row, a Column or a Folder"};
	const Result<std::vector<Entity>> boxes = FindBoxes(edit, arguments.Entities);
	if (!boxes)
		return boxes.GetError();
	if (boxes->empty())
		return Error{"Entities is empty"};
	const World& world = edit.Scene();
	const Entity parent = world.ParentOf(boxes->front());
	if (parent == Entity::None)
		return Error{std::format(
			"\"{}\" lies at the top, where there is nothing to put them into", world.NameOf(boxes->front()))};
	BoxSpot around{vec2(std::numeric_limits<float>::max())};
	vec2 high(std::numeric_limits<float>::lowest());
	std::vector<std::pair<Entity, BoxSpot>> inside;
	size_t index = 0;
	vec2 canvas = Canvas::UsualSize;
	{
		const InterfaceMap map(world, TextsOf(edit));
		if (const Canvas* top = world.TryGet<Canvas>(map.RoomOf(boxes->front()).Top))
			canvas = top->Size;
		for (const Entity entity : *boxes)
		{
			if (world.ParentOf(entity) != parent)
				return Error{std::format("\"{}\" and \"{}\" do not lie in the same item", world.NameOf(boxes->front()),
					world.NameOf(entity))};
			inside.emplace_back(entity, BoxSpot{map.Find(entity)->Low, map.Find(entity)->Size});
			around.Low = glm::min(around.Low, inside.back().second.Low);
			high = glm::max(high, inside.back().second.Low + inside.back().second.Size);
			index = std::max(index, world.IndexOf(entity) + 1);
		}
	}
	around.Size = high - around.Low;
	const int axis = arguments.Kind == InterfacePart::Column ? 1 : 0;
	if (isLine)
		std::ranges::stable_sort(
			inside, {}, [&](const auto& one) { return one.second.Low[axis] + one.second.Size[axis] / 2; });
	else // One covers the other as before.
		std::ranges::sort(inside, {}, [&](const auto& one) { return world.IndexOf(one.first); });

	CreateArguments create{
		.Kind = arguments.Kind, .Parent = world.IdOf(parent), .Index = static_cast<int>(index), .Name = arguments.Name};
	const float edge = arguments.Kind == InterfacePart::Panel ? UnitsOn(canvas, 24) : 0.0f;
	create.Low = ToJson(around.Low - edge);
	create.Size = ToJson(around.Size + edge * 2);
	const Result<Json> made = Create(edit, create, false);
	if (!made)
		return made.GetError();
	const Entity group = world.Find(*EntityId::Parse(made->Find("Entity")->AsString()));
	for (const auto& [entity, spot] : inside)
		if (const Result<void> good = edit.Move(entity, group); !good)
			return good.GetError();
	if (isLine)
	{
		// As far apart as they are on the average, and as far across as most of them begin.
		float sum = 0;
		bool startTogether = true, endTogether = true;
		for (const auto& [entity, spot] : inside)
		{
			sum += spot.Size[axis];
			startTogether &= std::abs(spot.Low[1 - axis] - around.Low[1 - axis]) < 1;
			endTogether &= std::abs(spot.Low[1 - axis] + spot.Size[1 - axis] - high[1 - axis]) < 1;
		}
		Stack stack = *world.TryGet<Stack>(group);
		stack.Gap = inside.size() > 1 ? std::max(std::round((around.Size[axis] - sum) / float(inside.size() - 1)), 0.0f)
									  : stack.Gap;
		stack.Align = startTogether ? StackAlign::Start : endTogether ? StackAlign::End : StackAlign::Middle;
		edit.SetComponent(group, stack);
		Box box = *world.TryGet<Box>(group);
		box.Fits = BoxFit::Both;
		edit.SetComponent(group, box);
		for (const auto& [entity, spot] : inside) // One that was stretched has no size of its own yet.
		{
			Box own = *world.TryGet<Box>(entity);
			own.Size = spot.Size;
			edit.SetComponent(entity, own);
		}
	}
	else
		for (const auto& [entity, spot] : inside)
			edit.SetComponent(entity,
				Placed(*world.TryGet<Box>(entity), around.Size + edge * 2, spot.Low - around.Low + edge, spot.Size));
	return made;
}

// --- from one Canvas to another ---

Result<Entity> FindCanvas(const EditContext& edit, EntityId id)
{
	const Result<Entity> entity = edit.Find(id);
	if (entity && !edit.Scene().Has<Canvas>(*entity))
		return Error{std::format("\"{}\" has no Canvas", edit.Scene().NameOf(*entity))};
	return entity;
}

Error NoLink(const World& world, Entity canvas, int index)
{
	return {std::format("\"{}\" has no link with the Index {}: its Canvas has {}", world.NameOf(canvas), index,
		world.TryGet<Canvas>(canvas)->Links.size())};
}

Result<Json> Link(EditContext& edit, const LinkArguments& arguments)
{
	const World& world = edit.Scene();
	const Result<Entity> from = FindCanvas(edit, arguments.From);
	if (!from)
		return from.GetError();
	Canvas canvas = *world.TryGet<Canvas>(*from);
	const bool isNew = arguments.Index < 0;
	if (!isNew && static_cast<size_t>(arguments.Index) >= canvas.Links.size())
		return NoLink(world, *from, arguments.Index);
	const size_t index = isNew ? canvas.Links.size() : static_cast<size_t>(arguments.Index);
	CanvasLink link = isNew ? CanvasLink() : canvas.Links[index];
	const bool isElsewhere = isNew || arguments.To;
	if (isElsewhere)
	{
		const Result<Entity> to = FindCanvas(edit, arguments.To);
		if (!to)
			return to.GetError();
		if (*to == *from)
			return Error{"a Canvas cannot open itself"};
		link.To = arguments.To;
	}
	if (!arguments.Opens.IsNull())
	{
		const Result<CanvasOpening> opens = FromJson<CanvasOpening>(arguments.Opens, "Interface.Link.Opens");
		if (!opens)
			return opens.GetError();
		link.Opens = *opens;
	}
	Entity by = Entity::None;
	if (arguments.By)
	{
		const Result<Entity> box = FindBox(edit, arguments.By);
		if (!box)
			return box.GetError();
		by = *box;
		if (CanvasAround(world, by) != *from)
			return Error{std::format("\"{}\" does not lie on \"{}\"", world.NameOf(by), world.NameOf(*from))};
		if (const std::optional<size_t> other = LinkBy(world, *from, by); other && *other != index)
			return Error{std::format("\"{}\" opens \"{}\" already, and one item opens one Canvas", world.NameOf(by),
				world.NameOf(world.Find(canvas.Links[*other].To)))};
		link.By = arguments.By;
	}
	if (isNew)
		canvas.Links.push_back(link);
	else
		canvas.Links[index] = link;
	edit.SetComponent(*from, canvas);
	if (by != Entity::None && !world.Has<Button>(by))
		edit.SetComponent(by, Button());
	if (const Entity to = world.Find(link.To); isElsewhere && !LeadsTo(world, to, *from))
	{
		Canvas opened = *world.TryGet<Canvas>(to);
		const bool isEmpty = std::ranges::none_of(world.InOrder(to), [&](Entity one) { return world.Has<Box>(one); });
		opened.IsShown &= !WaitsFor(opened, canvas);
		if (!SaysHowItBehaves(opened.Purpose))
			opened.IsMenu |= isEmpty || !ButtonsOn(world, to).empty();
		edit.SetComponent(to, opened);
	}
	return Json::MakeObject({{"Index", static_cast<int64_t>(index)}});
}

Result<Json> Unlink(EditContext& edit, const UnlinkArguments& arguments)
{
	const Result<Entity> from = FindCanvas(edit, arguments.From);
	if (!from)
		return from.GetError();
	Canvas canvas = *edit.Scene().TryGet<Canvas>(*from);
	if (static_cast<size_t>(arguments.Index) >= canvas.Links.size())
		return NoLink(edit.Scene(), *from, arguments.Index);
	canvas.Links.erase(canvas.Links.begin() + arguments.Index);
	edit.SetComponent(*from, canvas);
	return Json::MakeObject();
}

Result<Json> Use(EditContext& edit, const UseArguments& arguments)
{
	const World& world = edit.Scene();
	std::vector<Entity> named;
	for (const EntityId id : arguments.Canvases)
	{
		const Result<Entity> canvas = FindCanvas(edit, id);
		if (!canvas)
			return canvas.GetError();
		named.push_back(*canvas);
	}
	if (named.empty())
		return Error{"Canvases is empty"};
	const std::vector<Entity> all = CanvasesOf(world);
	const auto isStart = [&](Entity one) { return world.TryGet<Canvas>(one)->Purpose == CanvasPurpose::StartScreen; };
	const bool isUsual = SaysHowItBehaves(arguments.For), hadStart = std::ranges::any_of(all, isStart);
	const CanvasUse use = UsualFor(arguments.For);
	for (const Entity one : named)
	{
		Canvas canvas = *world.TryGet<Canvas>(one);
		canvas.Purpose = arguments.For;
		if (isUsual)
		{
			canvas.IsMenu = use.IsMenu;
			canvas.Layer = use.Layer;
		}
		edit.SetComponent(one, canvas);
	}
	// Whether a Canvas is there when the game begins depends on what the others are for: a Main Menu comes after a
	// Start Screen, and what a link opens after where that is.
	const bool hasStart = std::ranges::any_of(all, isStart);
	const auto isOpenedByThese = [&](Entity one)
	{
		return std::ranges::any_of(named,
			[&](Entity from)
			{
				const std::vector<CanvasLink>& links = world.TryGet<Canvas>(from)->Links;
				return std::ranges::find(links, world.IdOf(one), &CanvasLink::To) != links.end();
			});
	};
	Json changed = Json::MakeArray();
	for (const Entity one : all)
	{
		Canvas canvas = *world.TryGet<Canvas>(one);
		const bool isNamed = std::ranges::find(named, one) != named.end(), wasShown = canvas.IsShown,
				   isMain = canvas.Purpose == CanvasPurpose::MainMenu;
		if (isUsual && SaysHowItBehaves(canvas.Purpose) &&
			(isNamed || (isMain && (hadStart || hasStart)) || isOpenedByThese(one)))
			canvas.IsShown =
				UsualFor(canvas.Purpose).IsShown && !(isMain && hasStart) && (wasShown || !WaitsForLink(world, one));
		if (canvas.IsShown != wasShown)
			edit.SetComponent(one, canvas);
		else if (!isNamed)
			continue;
		changed.Append(Json::MakeObject(
			{{"Entity", world.IdOf(one).ToText()}, {"Name", world.NameOf(one)}, {"Purpose", ToJson(canvas.Purpose)},
				{"IsShown", canvas.IsShown}, {"IsMenu", canvas.IsMenu}, {"Layer", canvas.Layer}}));
	}
	return Json::MakeObject({{"Canvases", std::move(changed)}});
}

// --- reading ---

Json RectangleOf(const BoxPlace& box)
{
	vec2 low(std::numeric_limits<float>::max()), high(std::numeric_limits<float>::lowest());
	for (const vec2 corner : {vec2(0), vec2(box.Size.x, 0), vec2(0, box.Size.y), box.Size})
	{
		low = glm::min(low, box.Place(corner));
		high = glm::max(high, box.Place(corner));
	}
	const auto rounded = [](float value) { return std::round(double(value) * 10) / 10; };
	return Json::MakeArray({rounded(low.x), rounded(low.y), rounded(high.x - low.x), rounded(high.y - low.y)});
}

Result<Json> Read(Session& session, const ReadArguments& arguments)
{
	const World& world = session.Shown();
	const InterfacePlay* game = session.Game() ? &session.Game()->Interface() : nullptr;
	vec2 pixels = game ? game->Pixels() : InterfacePlay::UsualPixels;
	if (arguments.Width > 0)
		pixels.x = static_cast<float>(arguments.Width);
	if (arguments.Height > 0)
		pixels.y = static_cast<float>(arguments.Height);
	LayoutOptions options;
	if (arguments.Canvas)
	{
		options.Only = world.Find(arguments.Canvas);
		if (options.Only == Entity::None)
			return Error{std::format("there is no entity with the id {}", arguments.Canvas.ToText())};
		if (!world.Has<Canvas>(options.Only))
			return Error{std::format("\"{}\" has no Canvas", world.NameOf(options.Only))};
	}
	const InterfaceLayout layout = arguments.Canvas ? LayOut(world, session.Assets().Kept<TextBook>(), pixels, options)
													: session.InterfaceFor(pixels);
	Json canvases = Json::MakeArray();
	for (const CanvasPlace& canvas : layout.Canvases)
	{
		Json boxes = Json::MakeArray();
		for (uint32_t i = canvas.First; i < canvas.First + canvas.Count; i++)
		{
			const BoxPlace& box = layout.Boxes[i];
			Json one =
				Json::MakeObject({{"Entity", world.IdOf(box.Source).ToText()}, {"Name", world.NameOf(box.Source)},
					{"In", box.Parent < 0
							   ? Json()
							   : Json(world.IdOf(layout.Boxes[static_cast<size_t>(box.Parent)].Source).ToText())},
					{"Low", ToJson(box.Low)}, {"Size", ToJson(box.Size)}, {"Pixels", RectangleOf(box)}});
			if (!box.IsShown)
				one.Set("IsShown", false);
			if (box.Text)
			{
				one.Set("Text", box.Writing->Text);
				one.Set("Lines", box.Text->Lines.size());
				if (box.Text->Size.x > box.Size.x + 0.5f || box.Text->Size.y > box.Size.y + 0.5f)
					one.Set("TextIsLarger", ToJson(box.Text->Size));
			}
			if (box.Pressable)
			{
				one.Set("IsEnabled", box.Pressable->IsEnabled);
				if (game)
				{
					one.Set("IsChosen", game->Chosen() == box.Source);
					one.Set("IsHeld", game->Held() == box.Source);
				}
			}
			boxes.Append(std::move(one));
		}
		canvases.Append(Json::MakeObject(
			{{"Entity", canvas.Source == Entity::None ? Json() : Json(world.IdOf(canvas.Source).ToText())},
				{"Name", canvas.Source == Entity::None ? Json() : Json(world.NameOf(canvas.Source))},
				{"Size", ToJson(canvas.Room)}, {"IsMenu", canvas.Component && canvas.Component->IsMenu},
				{"Boxes", std::move(boxes)}}));
	}
	return Json::MakeObject({{"Pixels", ToJson(pixels)}, {"Canvases", std::move(canvases)}});
}

} // namespace

void AddInterfaceCommands(CommandRegistry& commands, Session& session)
{
	commands.AddEdit<CreateArguments>(
		{"Interface.Create", "Create interface",
			"Adds something to the interface of the game, which is seen on the screen and not in the world, and "
			"returns its id as Entity. All of it are entities with a Box below one with a Canvas; what is in a Box "
			"lies in it and over it. Everything is measured in units of the Canvas, which is 1920 x 1080 of them "
			"unless it says something else, from the upper left corner to the right and down. Component.Set changes "
			"how it looks: Picture, Label, Button, Stack. Render.Screenshot shows it."},
		[&](EditContext& edit, const CreateArguments& arguments)
		{ return Create(edit, arguments, static_cast<bool>(session.OpenPrefab())); });
	commands.AddEdit<PlaceArguments>(
		{"Interface.Place", "Place",
			"Moves Boxes and changes their size, in units of their Canvas. What they hold on to stays the same: the "
			"numbers in their Box follow. Interface.Read says where they are. Canvases are moved on the Interface "
			"page."},
		Place);
	commands.AddEdit<AnchorArguments>(
		{"Interface.Anchor", "Anchor",
			"Changes to what Boxes hold on when the screen has another shape, or what is around them another size."},
		SetAnchor);
	commands.AddEdit<AlignArguments>(
		{"Interface.Align", "Align",
			"Puts Boxes into line with each other, or a single one with what it lies in, or spreads them evenly."},
		Align);
	commands.AddEdit<WrapArguments>(
		{"Interface.Wrap", "Wrap",
			"Puts Boxes that lie in the same item together into a new one, right where they are, or Canvases into a "
			"Folder, and returns that as Entity."},
		[&](EditContext& edit, const WrapArguments& arguments)
		{ return Wrap(edit, arguments, static_cast<bool>(session.OpenPrefab())); });
	commands.AddEdit<LinkArguments>(
		{"Interface.Link", "Link",
			"Says that a click on something of one Canvas opens another one in the game, as from a main menu to its "
			"options, or changes such a link. No script is needed for it, and OnClick is still called. To get back, "
			"make a link from the other Canvas to this one; Esc and the right button of a gamepad do it as well if it "
			"is a menu. Returns the Index of the link in the Links of From."},
		Link);
	commands.AddEdit<UnlinkArguments>({"Interface.Unlink", "Unlink",
										  "Takes away such a link. Both Canvases and the button stay as they are: "
										  "whether the other one is shown when "
										  "the game begins is its own IsShown."},
		Unlink);
	commands.AddEdit<UseArguments>(
		{"Interface.Use", "Change what a Canvas is for",
			"Says what Canvases are for, and gives them the IsShown, IsMenu and Layer that are usual for that. A "
			"StartScreen, a MainMenu and a HeadsUpDisplay are shown when the game begins; the others wait for a link "
			"(Interface.Link), for a script or, a PauseMenu, for Esc. As long as there is a StartScreen, no MainMenu "
			"is shown at the beginning: link the one to the other. One that is hidden and that a link opens stays "
			"hidden. Custom and NotSet leave IsShown, IsMenu and Layer as they are, for Component.Set. Returns what "
			"became of each Canvas, also of others that are shown or hidden now because of it."},
		Use);
	commands.AddQuery<ReadArguments>(
		{"Interface.Read", "Read interface",
			"Where everything of the interface lies, in the order in which it is drawn: of the scene, or of the game "
			"while one is played. Low and Size are in units and in what it lies In, before it is turned; Pixels is "
			"[left, top, width, height] in the picture. TextIsLarger: how much room a text takes that does not fit "
			"into its Box."},
		[&](const ReadArguments& arguments) { return Read(session, arguments); });
}

} // namespace Engine::Editor
