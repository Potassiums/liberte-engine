#include "Engine/Interface/InterfaceComponents.h"

#include <array>

namespace Engine
{

namespace
{

constexpr FieldOptions s_Tint = {
	.Note = "Linear, with the opacity last. Multiplied with the texture", .Min = 0, .IsColor = true};
constexpr FieldOptions s_Color = {.Note = "Linear, with the opacity last", .Min = 0, .IsColor = true};

FieldOptions TintWhile(std::string_view note)
{
	return {.Note = note, .Min = 0, .IsColor = true};
}

} // namespace

AnchorSides SidesOf(BoxAnchor anchor)
{
	const int number = static_cast<int>(anchor);
	if (anchor < BoxAnchor::TopEdge)
		return {vec2(number % 3, number / 3) * 0.5f};
	if (anchor < BoxAnchor::LeftEdge)
		return {vec2(0, number - static_cast<int>(BoxAnchor::TopEdge)) * 0.5f, true, false};
	if (anchor < BoxAnchor::Everything)
		return {vec2(number - static_cast<int>(BoxAnchor::LeftEdge), 0) * 0.5f, false, true};
	return {vec2(0), true, true};
}

BoxAnchor AnchorOf(const AnchorSides& sides)
{
	const auto third = [](float at) { return at < 0.25f ? 0 : at > 0.75f ? 2 : 1; };
	const int x = third(sides.At.x), y = third(sides.At.y);
	if (sides.IsStretchedX && sides.IsStretchedY)
		return BoxAnchor::Everything;
	if (sides.IsStretchedX)
		return static_cast<BoxAnchor>(static_cast<int>(BoxAnchor::TopEdge) + y);
	if (sides.IsStretchedY)
		return static_cast<BoxAnchor>(static_cast<int>(BoxAnchor::LeftEdge) + x);
	return static_cast<BoxAnchor>(y * 3 + x);
}

void Describe(EnumBuilder<CanvasOpening>& type)
{
	type.Name("CanvasOpening");
	type.Value("InItsPlace", CanvasOpening::InItsPlace, "The Canvas that leads there is hidden meanwhile");
	type.Value("OnTop", CanvasOpening::OnTop, "The Canvas that leads there can still be seen behind it");
}

void Describe(StructBuilder<CanvasLink>& type)
{
	type.Name("CanvasLink");
	type.Field("To", &CanvasLink::To, {.Note = "The Canvas that is opened"});
	type.Field("By", &CanvasLink::By,
		{.Note = "What is clicked for that: something with a Button on the Canvas that has this link. Null: nothing "
				 "yet"});
	type.Field("Opens", &CanvasLink::Opens);
}

void Describe(EnumBuilder<CanvasPurpose>& type)
{
	type.Name("CanvasPurpose");
	type.Value("NotSet", CanvasPurpose::NotSet).Value("StartScreen", CanvasPurpose::StartScreen);
	type.Value("MainMenu", CanvasPurpose::MainMenu);
	type.Value("PauseMenu", CanvasPurpose::PauseMenu,
		"Esc, or the menu button of a gamepad, opens and closes it, and the game stands still behind it");
	type.Value("Settings", CanvasPurpose::Settings).Value("Inventory", CanvasPurpose::Inventory);
	type.Value("Dialogue", CanvasPurpose::Dialogue).Value("HeadsUpDisplay", CanvasPurpose::HeadsUpDisplay);
	type.Value("GameOver", CanvasPurpose::GameOver).Value("Custom", CanvasPurpose::Custom);
}

CanvasUse UsualFor(CanvasPurpose purpose)
{
	switch (purpose)
	{
	case CanvasPurpose::StartScreen:
		return {.IsShown = true, .IsMenu = true, .Layer = 40};
	case CanvasPurpose::MainMenu:
		return {.IsShown = true, .IsMenu = true, .Layer = 30};
	case CanvasPurpose::PauseMenu:
		return {.IsShown = false, .IsMenu = true, .Layer = 20};
	case CanvasPurpose::Settings:
		return {.IsShown = false, .IsMenu = true, .Layer = 50};
	case CanvasPurpose::Inventory:
	case CanvasPurpose::Dialogue:
		return {.IsShown = false, .IsMenu = true, .Layer = 10};
	case CanvasPurpose::GameOver:
		return {.IsShown = false, .IsMenu = true, .Layer = 30};
	case CanvasPurpose::NotSet:
	case CanvasPurpose::HeadsUpDisplay:
	case CanvasPurpose::Custom:
		break;
	}
	return {};
}

void Describe(StructBuilder<Canvas>& type)
{
	type.Name("Canvas").FormerName("Screen").Note(
		"What lies below this entity is seen on the screen and not in the world: a menu, or what shows health "
		"and points. The entities below it have a Box");
	type.Field("Size", &Canvas::Size,
		{.Note = "In its own units, in which everything below it is measured. A room of this size always fits onto the "
				 "screen as a whole; on a screen of another shape there is more of it at two sides",
			.Min = 16,
			.Max = 16384});
	type.Field("Color", &Canvas::Color,
		{.Note = "Linear, and how much it covers. Behind everything on it, over the whole screen",
			.Min = 0,
			.IsColor = true});
	type.Field("Purpose", &Canvas::Purpose,
		{.Note = "What it is for. Interface.Use sets it together with IsShown, IsMenu and Layer as they are usual for "
				 "it"});
	type.Field("HasWholeSteps", &Canvas::HasWholeSteps,
		{.Note = "For pixel art: a unit is always one, two, three or more whole pixels. Then there is more room at the "
				 "sides"});
	type.Field("Layer", &Canvas::Layer,
		{.Note = "Higher ones cover lower ones. In the same layer, later ones in the outliner cover earlier ones"});
	type.Field("IsShown", &Canvas::IsShown);
	type.Field("IsMenu", &Canvas::IsMenu,
		{.Note =
				"While it is shown, the mouse and the keys that choose and press buttons (arrows, Tab, Enter, Space; "
				"D-pad, left stick and lower button of a gamepad) are for it alone, and not for the game or for "
				"Canvases below it. Other keys still reach the game, and so does Escape unless it closes a menu that a "
				"link has opened, or a Pause Menu"});
	type.Field("Place", &Canvas::Place,
		{.Note = "Where its upper left corner lies on the editor's Interface page, to the right and down, if it "
				 "IsPlaced. The game does not care",
			.Min = -1e7,
			.Max = 1e7});
	type.Field("IsPlaced", &Canvas::IsPlaced, {.Note = "Without, the page puts it to the right of the others"});
	type.Field("Links", &Canvas::Links,
		{.Note = "Which Canvases its buttons open. A link that leads back closes them again, and so do Esc and the "
				 "right button of a gamepad if they are menus. Interface.Link makes one with all it takes"});
}

void Describe(StructBuilder<CanvasFolder>& type)
{
	type.Name("CanvasFolder")
		.Note("Keeps the Canvases below this entity together on the editor's Interface page. The "
			  "game does not care");
	type.Field("Color", &CanvasFolder::Color, {.Note = "Linear. Of its frame on the page", .Min = 0, .IsColor = true});
}

void Describe(EnumBuilder<BoxAnchor>& type)
{
	type.Name("BoxAnchor");
	type.Value("TopLeft", BoxAnchor::TopLeft).Value("Top", BoxAnchor::Top).Value("TopRight", BoxAnchor::TopRight);
	type.Value("Left", BoxAnchor::Left).Value("Middle", BoxAnchor::Middle).Value("Right", BoxAnchor::Right);
	type.Value("BottomLeft", BoxAnchor::BottomLeft).Value("Bottom", BoxAnchor::Bottom);
	type.Value("BottomRight", BoxAnchor::BottomRight);
	type.Value(
		"TopEdge", BoxAnchor::TopEdge, "Along the upper edge: as wide as what is around it, less Left and Right");
	type.Value("MiddleRow", BoxAnchor::MiddleRow, "Across the middle, less Left and Right");
	type.Value("BottomEdge", BoxAnchor::BottomEdge, "Along the lower edge, less Left and Right");
	type.Value(
		"LeftEdge", BoxAnchor::LeftEdge, "Along the left edge: as high as what is around it, less Top and Bottom");
	type.Value("MiddleColumn", BoxAnchor::MiddleColumn, "Down the middle, less Top and Bottom");
	type.Value("RightEdge", BoxAnchor::RightEdge, "Along the right edge, less Top and Bottom");
	type.Value("Everything", BoxAnchor::Everything, "All that is around it, less Left, Top, Right and Bottom");
}

void Describe(EnumBuilder<BoxFit>& type)
{
	type.Name("BoxFit");
	type.Value("Nothing", BoxFit::Nothing, "It has its Size");
	type.Value("Width", BoxFit::Width, "As wide as its Label or its Stack needs");
	type.Value("Height", BoxFit::Height, "As high as its Label or its Stack needs");
	type.Value("Both", BoxFit::Both);
}

void Describe(StructBuilder<Box>& type)
{
	constexpr std::string_view Wide = "Anchor: TopEdge, MiddleRow, BottomEdge, Everything",
							   High = "Anchor: LeftEdge, MiddleColumn, RightEdge, Everything";
	type.Name("Box").Note(
		"A rectangle on the screen, below an entity with a Canvas or in another Box. A child of a Stack gets its place "
		"from the Stack; Anchor and Position do not count for it then");
	type.Field("Anchor", &Box::Anchor, {.Note = "Where it holds on to what is around it"});
	type.Field("Position", &Box::Position,
		{.Note = "How far its own corner, edge or middle of that name is from there, to the right and down. In a "
				 "direction in which it is stretched it does not count"});
	type.Field("Size", &Box::Size,
		{.Note = "In a direction in which it is stretched, or that Fits decides, it does not count", .Min = 0});
	type.Field("Left", &Box::Left, {.Note = "So much is kept free there", .GoesWith = Wide});
	type.Field("Top", &Box::Top, {.Note = "So much is kept free there", .GoesWith = High});
	type.Field("Right", &Box::Right, {.Note = "So much is kept free there", .GoesWith = Wide});
	type.Field("Bottom", &Box::Bottom, {.Note = "So much is kept free there", .GoesWith = High});
	type.Field("Fits", &Box::Fits, {.Note = "Whether it is as large as what is in it: its Label or its Stack"});
	type.Field("Grow", &Box::Grow,
		{.Note = "In a Stack: which share of the room that is left over it takes. Two with 1 take half each",
			.Min = 0});
	type.Field("Turn", &Box::Turn, {.Note = "Clockwise, about its Pivot, with all that is in it", .Unit = "degrees"});
	type.Field("Scale", &Box::Scale, {.Note = "From its Pivot, with all that is in it. Its place in a Stack stays"});
	type.Field(
		"Pivot", &Box::Pivot, {.Note = "What stays where it is when it is turned: 0, 0 is the upper left corner"});
	type.Field("Opacity", &Box::Opacity, {.Note = "Of all that is in it", .Min = 0, .Max = 1});
	type.Field("IsShown", &Box::IsShown,
		{.Note = "With all that is in it. What is not shown takes no room in a Stack and cannot be clicked"});
	type.Field("Clips", &Box::Clips, {.Note = "What is in it ends at its edges"});
	type.Field("BlocksPointer", &Box::BlocksPointer,
		{.Note = "What the mouse does on it does not reach the game: for windows. Buttons always do that"});
}

void Describe(EnumBuilder<StackDirection>& type)
{
	type.Name("StackDirection").Value("Row", StackDirection::Row).Value("Column", StackDirection::Column);
}

void Describe(EnumBuilder<StackAlign>& type)
{
	type.Name("StackAlign").Value("Start", StackAlign::Start, "Left in a column, at the top in a row");
	type.Value("Middle", StackAlign::Middle).Value("End", StackAlign::End);
	type.Value("Stretched", StackAlign::Stretched, "All as wide as the column, or as high as the row");
}

void Describe(EnumBuilder<StackSpread>& type)
{
	type.Name("StackSpread").Value("Start", StackSpread::Start);
	type.Value("Middle", StackSpread::Middle).Value("End", StackSpread::End);
	type.Value("Apart", StackSpread::Apart, "From the first edge to the last, with the same room between them");
}

void Describe(StructBuilder<Stack>& type)
{
	type.Name("Stack").Note("Puts the Boxes right below this one side by side or one below the other, in the order of "
							"the outliner: for the buttons of a menu, or, with PerLine, for the squares of an "
							"inventory");
	type.Field("Direction", &Stack::Direction);
	type.Field("Gap", &Stack::Gap, {.Note = "Between them"});
	type.Field("Padding", &Stack::Padding, {.Note = "Between them and the edges: left and right, top and bottom"});
	type.Field("Align", &Stack::Align, {.Note = "Where they lie across the direction"});
	type.Field("Spread", &Stack::Spread, {.Note = "Where they lie along the direction if there is room left over"});
	type.Field("PerLine", &Stack::PerLine,
		{.Note = "After so many the next line begins. 0: all are in one", .Min = 0, .Max = 1000});
}

void Describe(EnumBuilder<PictureGradient>& type)
{
	type.Name("PictureGradient").Value("Plain", PictureGradient::Plain, "Color alone");
	type.Value("Down", PictureGradient::Down, "From Color at the top to SecondColor at the bottom");
	type.Value("Right", PictureGradient::Right, "From Color at the left to SecondColor at the right");
	type.Value("Outward", PictureGradient::Outward, "From Color in the middle to SecondColor at the edges");
}

void Describe(EnumBuilder<PicturePart>& type)
{
	type.Name("PicturePart");
	type.Value("FromLeft", PicturePart::FromLeft).Value("FromRight", PicturePart::FromRight);
	type.Value("FromTop", PicturePart::FromTop).Value("FromBottom", PicturePart::FromBottom);
	type.Value("Around", PicturePart::Around, "Clockwise around the middle, from the top: for what has to recharge");
}

void Describe(EnumBuilder<PictureBorder>& type)
{
	type.Name("PictureBorder").Value("Inside", PictureBorder::Inside, "Along the edge, within the Box");
	type.Value("Middle", PictureBorder::Middle, "Half of it within the Box and half around it");
	type.Value("Outside", PictureBorder::Outside, "Around the Box");
}

void Describe(StructBuilder<Picture>& type)
{
	type.Name("Picture").Note("Fills its Box: with a texture or a frame of it, or without one with a plain colour, "
							  "which with Radius, Border, Gradient and Shadow makes panels, bars and buttons");
	type.Field("IsFilled", &Picture::IsFilled,
		{.Note = "Whether its area is seen. Without, there are only its Border and its shadows"});
	type.Field("Texture", &Picture::Texture, {.Note = "None: it is a plain area", .AssetKind = "Texture"});
	type.Field("Frame", &Picture::Frame, {.Note = "Its number in the texture's Sheet", .Min = 0});
	type.Field("Fill", &Picture::Fill, {.Note = "What happens when the Box is not as large as the frame"});
	type.Field("PixelSize", &Picture::PixelSize,
		{.Note = "How large a pixel of the texture is where it is not stretched",
			.Min = 0.01,
			.GoesWith = "Fill: Sliced, Tiled"});
	type.Field("Color", &Picture::Color, s_Tint);
	type.Field("Gradient", &Picture::Gradient);
	type.Field("SecondColor", &Picture::SecondColor,
		{.Note = "Linear, with the opacity last",
			.Min = 0,
			.IsColor = true,
			.GoesWith = "Gradient: Down, Right, Outward"});
	type.Field(
		"Radius", &Picture::Radius, {.Note = "Of its corners. More than half its height makes it round", .Min = 0});
	type.Field("Border", &Picture::Border, {.Note = "How wide the line along its edge is", .Min = 0});
	type.Field("BorderColor", &Picture::BorderColor, s_Color);
	type.Field("BorderPlace", &Picture::BorderPlace);
	type.Field("Shadow", &Picture::Shadow,
		{.Note = "How soft its shadow is, in units. 0: it has none. With a bright colour and no offset it glows",
			.Min = 0});
	type.Field("ShadowOffset", &Picture::ShadowOffset, {.Note = "To the right and down"});
	type.Field("ShadowSpread", &Picture::ShadowSpread,
		{.Note = "How much farther than itself the shadow reaches on every side. Below 0: less far"});
	type.Field("ShadowColor", &Picture::ShadowColor, s_Color);
	type.Field("InnerShadow", &Picture::InnerShadow,
		{.Note = "How soft a shadow is that its edge throws into it, as if it were sunk in. 0: there is none",
			.Min = 0});
	type.Field("InnerShadowOffset", &Picture::InnerShadowOffset, {.Note = "To the right and down"});
	type.Field("InnerShadowColor", &Picture::InnerShadowColor, s_Color);
	type.Field("Part", &Picture::Part,
		{.Note = "How much of it is seen, from 0 to 1, while its shape stays the same: for health and for loading",
			.Min = 0,
			.Max = 1});
	type.Field("PartFrom", &Picture::PartFrom, {.Note = "Where the part that is seen begins"});
}

void Describe(EnumBuilder<TextAlign>& type)
{
	type.Name("TextAlign").Value("Left", TextAlign::Left).Value("Middle", TextAlign::Middle);
	type.Value("Right", TextAlign::Right);
}

void Describe(EnumBuilder<TextPlace>& type)
{
	type.Name("TextPlace").Value("Top", TextPlace::Top).Value("Middle", TextPlace::Middle);
	type.Value("Bottom", TextPlace::Bottom);
}

void Describe(StructBuilder<Label>& type)
{
	type.Name("Label").Note("Writes a text into its Box, over its Picture if it has one");
	type.Field("Text", &Label::Text);
	type.Field("Font", &Label::Font, {.Note = "None: Inter, which the engine brings", .AssetKind = "Font"});
	type.Field("Size", &Label::Size, {.Note = "Of the letters", .Min = 1, .Max = 2000});
	type.Field("Color", &Label::Color, s_Color);
	type.Field("Align", &Label::Align, {.Note = "Where its lines begin or end"});
	type.Field("Place", &Label::Place, {.Note = "Where it lies in its Box if there is more room than it needs"});
	type.Field("Wraps", &Label::Wraps, {.Note = "Whether a line that is longer than its Box goes on in the next"});
	type.Field("LineHeight", &Label::LineHeight,
		{.Note = "From one line to the next, in sizes of the letters", .Min = 0.5, .Max = 5});
	type.Field("Spacing", &Label::Spacing, {.Note = "More room between letters, or less, in hundredths of their size"});
	type.Field("HasEvenDigits", &Label::HasEvenDigits,
		{.Note = "All digits are as wide as the widest: for a number that changes, so that nothing jumps"});
	type.Field("Outline", &Label::Outline, {.Note = "How wide the line around the letters is", .Min = 0, .Max = 100});
	type.Field("OutlineColor", &Label::OutlineColor, s_Color);
	type.Field("ShadowOffset", &Label::ShadowOffset, {.Note = "To the right and down. 0, 0: it has no shadow"});
	type.Field("ShadowColor", &Label::ShadowColor, s_Color);
}

void Describe(StructBuilder<Button>& type)
{
	type.Name("Button").Note(
		"Makes its Box something that is clicked, or chosen with keys or a gamepad and pressed. Scripts on it and on "
		"the entities above it get OnClick. It has no looks of its own: those are its Picture and what is in it, such "
		"as a Label, and the colours here are multiplied with all of that");
	type.Field("IsEnabled", &Button::IsEnabled);
	type.Field("IsFirst", &Button::IsFirst,
		{.Note = "In a Canvas that IsMenu: it is chosen when the menu is opened with keys or a gamepad. Without one "
				 "that is it is the first"});
	type.Field("ChosenColor", &Button::ChosenColor,
		TintWhile("While the mouse is over it, or keys have chosen it. Above 1 it gets brighter"));
	type.Field("PressedColor", &Button::PressedColor, TintWhile("While it is held down"));
	type.Field("DisabledColor", &Button::DisabledColor, TintWhile("While it is not enabled"));
	type.Field(
		"ChosenScale", &Button::ChosenScale, {.Note = "How large it is while it is chosen", .Min = 0, .Max = 10});
	type.Field("PressedScale", &Button::PressedScale, {.Note = "And while it is held down", .Min = 0, .Max = 10});
	type.Field("ChosenFrame", &Button::ChosenFrame,
		{.Note = "Another frame of its Picture for that. -1: the same", .Min = -1});
	type.Field("PressedFrame", &Button::PressedFrame, {.Min = -1});
	type.Field("DisabledFrame", &Button::DisabledFrame, {.Min = -1});
	type.Field("FadeSeconds", &Button::FadeSeconds,
		{.Note = "How long it takes from one look to another", .Unit = "s", .Min = 0, .Max = 10});
}

} // namespace Engine
