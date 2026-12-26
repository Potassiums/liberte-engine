// How what is selected in an interface looks: its row or column, its fill, its stroke, its effects and its text. The
// values are those of its Picture, its Label and its Stack.
#include "Editor/GameInterface/BoxTools.h"
#include "Editor/Window/GameInterface/InterfaceRows.h"

#include <imgui_internal.h>

#include <algorithm>
#include <charconv>

namespace Engine::Editor::Ui
{

namespace
{

std::string HexOf(vec4 color)
{
	const vec3 screen = glm::round(ToSrgb(vec3(color) / std::max({color.r, color.g, color.b, 1.0f})) * 255.0f);
	return std::format("{:02X}{:02X}{:02X}", int(screen.r), int(screen.g), int(screen.b));
}

// "#1b2430", "1B2430" or "abc" as programs for pictures and web pages write them.
std::optional<vec3> ReadHex(std::string_view text)
{
	std::string digits;
	for (const char letter : text)
		if (letter != '#' && letter != ' ')
			digits += letter;
	if (digits.size() == 3)
		digits = {digits[0], digits[0], digits[1], digits[1], digits[2], digits[2]};
	uint32_t number = 0;
	const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), number, 16);
	if (digits.size() != 6 || error != std::errc() || end != digits.data() + digits.size())
		return {};
	return FromSrgb(vec3(float(number >> 16 & 255), float(number >> 8 & 255), float(number & 255)) / 255.0f);
}

} // namespace

bool InterfaceDetails::AreTexts() const
{
	return std::ranges::all_of(m_Ids, [&](EntityId id) { return Scene().Has<Label>(Scene().Find(id)); });
}

std::vector<EntityId> InterfaceDetails::Texts() const
{
	std::vector<EntityId> ids;
	for (const EntityId box : m_Ids)
		if (const EntityId id = LabelOf(Scene(), Scene().Find(box)); id && std::ranges::find(ids, id) == ids.end())
			ids.push_back(id);
	return ids;
}

std::vector<EntityId> InterfaceDetails::Pictures(const std::function<bool(const Picture&)>& isMeant) const
{
	std::vector<EntityId> ids = m_Ids;
	std::erase_if(ids,
		[&](EntityId id)
		{
			const Picture* picture = Scene().TryGet<Picture>(Scene().Find(id));
			return !picture || (isMeant && !isMeant(*picture));
		});
	return ids;
}

float InterfaceDetails::Units(float size) const
{
	const Entity top = m_Map->RoomOf(Scene().Find(m_Ids.back())).Top;
	const Engine::Canvas* canvas = top == Entity::None ? nullptr : Scene().TryGet<Engine::Canvas>(top);
	const vec2 usual = Engine::Canvas::UsualSize;
	return std::max(std::round(size * (canvas ? canvas->Size : usual).y / usual.y), 1.0f);
}

void InterfaceDetails::GivePictures(Json fields)
{
	std::vector<EntityId> ids = m_Ids;
	std::erase_if(ids, [&](EntityId id) { return Scene().Has<Picture>(Scene().Find(id)); });
	if (!ids.empty())
		Do("Component.Add",
			Json::MakeObject({{"Entities", ToJson(ids)}, {"Component", "Picture"}, {"Fields", std::move(fields)}}));
}

void InterfaceDetails::DrawPaint(Rows& rows, const Paint& paint)
{
	const vec4 now = paint.Of(paint.Ids.back());
	const auto isOther = [&](const auto& differs)
	{ return std::ranges::any_of(paint.Ids, [&](EntityId id) { return differs(paint.Of(id)); }); };
	const bool isMixed = isOther([&](vec4 color) { return vec3(color) != vec3(now); });
	const auto opacityWith = [&](float opacity) { return paint.ComesWithColor && opacity <= 0 ? 1.0f : opacity; };
	const float gap = Pixels(4), swatch = Pixels(30), share = Pixels(66);

	ImGui::SetCursorScreenPos({rows.Left, rows.Y});
	vec4 color = now;
	const Edit picked = ColorField(std::format("##{}", paint.Name).c_str(), color, true, swatch, false);
	if (now.a <= 0 && vec3(color) != vec3(now)) // And not while it is made to be seen through.
		color.a = opacityWith(color.a);
	Hold(picked, [&] { Set(paint.Ids, paint.Component, paint.Field, ToJson(color)); });
	Hint("Click to choose a colour");

	ImGui::SetCursorScreenPos({rows.Left + swatch + gap, rows.Y});
	std::string hex = paint.ComesWithColor && now.a <= 0 ? "" : HexOf(now); // There is none yet, not even black.
	const Edit typed =
		TextField(std::format("##{} hex", paint.Name).c_str(), hex, rows.Width - swatch - share - 2 * gap, isMixed);
	if (typed.IsDone)
	{
		if (const std::optional<vec3> read = ReadHex(hex))
			Hold(typed,
				[&]
				{
					for (const EntityId id : paint.Ids) // How much of it is seen stays.
						Set({&id, 1}, paint.Component, paint.Field, ToJson(vec4(*read, opacityWith(paint.Of(id).a))));
				});
		else
			m_Workspace.Say(
				std::format("\"{}\" is no colour. It takes six digits, as in 1B2430", hex), LogLevel::Warning);
	}
	Hint("The colour as six digits, as web pages and other programs write it");

	ImGui::SetCursorScreenPos({rows.Left + rows.Width - share, rows.Y});
	const std::string field = std::format("{}.a", paint.Field);
	NumberOfAll(
		paint.Ids, std::format("##{} opacity", paint.Name).c_str(), share,
		{.Low = 0, .High = 100, .Step = 1, .Unit = "%", .IsWhole = true}, "How much of the colour is seen",
		[&](EntityId id) { return double(paint.Of(id).a) * 100; },
		[&](float value) { Set(paint.Ids, paint.Component, field.c_str(), value / 100); });
	rows.Next();
}

template <class T>
InterfaceDetails::Paint InterfaceDetails::PaintOf(
	const char* name, const char* component, const char* field, vec4 T::* member, std::vector<EntityId> ids) const
{
	return {name, component, field, std::move(ids),
		[this, member](EntityId id) { return Scene().TryGet<T>(Scene().Find(id))->*member; }};
}

// --- rows and columns ---

void InterfaceDetails::DrawStack(Rows& rows)
{
	std::vector<EntityId> ids = m_Ids, others;
	const auto hasOne = [&](EntityId id) { return Scene().Has<Stack>(Scene().Find(id)); };
	for (const EntityId id : ids)
		if (!hasOne(id))
			others.push_back(id);
	std::erase_if(ids, [&](EntityId id) { return !hasOne(id); });
	if (ids.empty())
	{
		if (AreTexts()) // Nothing lies in them.
			return;
		if (rows.Heading("Auto Layout", "##add layout", Icon::Plus, "Puts what lies in it into a row or a column"))
			Hold(s_Click,
				[&]
				{
					Do("Component.Add",
						Json::MakeObject({{"Entities", ToJson(others)}, {"Component", "Stack"},
							{"Fields", Json::MakeObject({{"Gap", Units(10)}, {"Padding", ToJson(vec2(Units(10)))}})}}));
				});
		return;
	}
	if (rows.Heading("Auto Layout", "##remove layout", Icon::Minus, "What lies in it can be put anywhere again"))
		return Hold(s_Click,
			[&] { Do("Component.Remove", Json::MakeObject({{"Entities", ToJson(ids)}, {"Component", "Stack"}})); });
	static const std::string directions[] = {"Row", "Column"},
							 aligns[] = {"At the start", "In the middle", "At the end", "Stretched"},
							 spreads[] = {"From the start", "In the middle", "To the end", "Apart"};
	ChoiceOf<Stack>(ids, rows.Cell(0, 2), {"##direction", "Stack", "Direction", "Side by side, or one below the other"},
		&Stack::Direction, directions);
	NumberOf<Stack>(ids, rows.Cell(1, 2), {"##gap", "Stack", "Gap", "Between one and the next"},
		[](const Stack& stack) { return stack.Gap; }, {.Step = 1, .Letter = "Gap"});
	rows.Next();
	for (int axis = 0; axis < 2; axis++)
		NumberOf<Stack>(ids, rows.Cell(axis, 2),
			{axis == 0 ? "##padding x" : "##padding y", "Stack", axis == 0 ? "Padding.x" : "Padding.y",
				axis == 0 ? "Between them and the left and the right edge"
						  : "Between them and the upper and the lower edge"},
			[axis](const Stack& stack) { return stack.Padding[axis]; },
			{.Step = 1, .Letter = axis == 0 ? "Sides" : "Ends"});
	rows.Next();
	ChoiceOf<Stack>(ids, rows.Cell(0, 2), {"##across", "Stack", "Align", "Where they lie across the direction"},
		&Stack::Align, aligns);
	ChoiceOf<Stack>(ids, rows.Cell(1, 2),
		{"##along", "Stack", "Spread", "Where they lie along the direction if there is room left over"}, &Stack::Spread,
		spreads);
	rows.Next();
	NumberOf<Stack>(ids, rows.Cell(0, 2),
		{"##per line", "Stack", "PerLine", "After so many the next line begins, as in an inventory. 0: all are in one"},
		[](const Stack& stack) { return stack.PerLine; },
		{.Low = 0, .High = 1000, .Step = 0.2, .IsWhole = true, .Letter = "Per line"});
	rows.Next();
}

// --- looks ---

void InterfaceDetails::DrawAppearance(Rows& rows)
{
	const std::vector<EntityId> ids = m_Ids, pictures = Pictures();
	rows.Heading("Appearance");
	NumberOf<Box>(
		ids, rows.Cell(0, 2), {"##opacity", "Box", "Opacity", "How much of it is seen, with everything in it"},
		[](const Box& box) { return box.Opacity; },
		{.Low = 0, .High = 100, .Step = 1, .Unit = "%", .IsWhole = true, .Letter = "Opacity"}, 100);
	if (!pictures.empty())
		NumberOf<Picture>(pictures, rows.Cell(1, 2), {"##radius", "Picture", "Radius", "How round its corners are"},
			[](const Picture& picture) { return picture.Radius; },
			{.Low = 0, .High = 1e4, .Step = 1, .Letter = "Radius"});
	rows.Next();
}

void InterfaceDetails::DrawFill(Rows& rows)
{
	const bool areTexts = AreTexts();
	if (areTexts)
	{
		rows.Heading("Fill");
		DrawPaint(rows, PaintOf<Label>("fill", "Label", "Color", &Label::Color, Texts()));
	}
	const std::vector<EntityId> filled = Pictures([](const Picture& picture) { return picture.IsFilled; });
	const char* name = areTexts ? "Background" : "Fill";
	if (filled.empty())
	{
		if (rows.Heading(name, "##add fill", Icon::Plus, "Gives it a colour or a picture"))
			Hold(s_Click,
				[&]
				{
					const std::vector<EntityId> pictures = Pictures();
					Set(pictures, "Picture", "IsFilled", true);
					GivePictures(Json::MakeObject({{"Color", ToJson(vec4(FromSrgb(vec3(0.85f)), 1))}}));
				});
		return;
	}
	if (rows.Heading(name, "##remove fill", Icon::Minus, "Its middle is seen through. The colour is kept"))
		return Hold(s_Click, [&] { Set(filled, "Picture", "IsFilled", false); });
	DrawPictureFill(rows, filled);
}

void InterfaceDetails::DrawGround(Rows& rows)
{
	rows.Heading("Fill");
	Paint paint = PaintOf<Engine::Canvas>("fill", "Canvas", "Color", &Engine::Canvas::Color, m_Ids);
	paint.ComesWithColor = true;
	DrawPaint(rows, paint);
}

void InterfaceDetails::DrawPictureFill(Rows& rows, std::span<const EntityId> ids)
{
	static const std::string gradients[] = {"Solid", "Gradient, down", "Gradient, right", "Gradient, outward"},
							 fills[] = {"Stretched", "Sliced", "Tiled"};
	const World& world = Scene();
	const std::vector<EntityId> all(ids.begin(), ids.end());
	ChoiceOf<Picture>(ids, rows.Cell(0, 1), {"##gradient", "Picture", "Gradient", "One colour, or from one to another"},
		&Picture::Gradient, gradients);
	rows.Next();
	DrawPaint(rows, PaintOf<Picture>(AreTexts() ? "background" : "fill", "Picture", "Color", &Picture::Color, all));
	const auto pictureOf = [&](EntityId id) -> const Picture& { return *world.TryGet<Picture>(world.Find(id)); };
	if (pictureOf(ids.back()).Gradient != PictureGradient::Plain)
		DrawPaint(rows, PaintOf<Picture>("second fill", "Picture", "SecondColor", &Picture::SecondColor, all));
	const float cell = rows.Cell(0, 1);
	AssetId texture = pictureOf(ids.back()).Texture;
	const bool isMixed = std::ranges::any_of(ids, [&](EntityId id) { return pictureOf(id).Texture != texture; });
	ImGui::PushID("texture");
	if (m_TextureField.Draw(m_Workspace, texture, "Texture", cell, {.IsMixed = isMixed, .None = "No texture"}))
		Hold(s_Click, [&] { Set(ids, "Picture", "Texture", ToJson(texture)); });
	ImGui::PopID();
	rows.Next();
	if (!pictureOf(ids.back()).Texture)
		return;
	ChoiceOf<Picture>(ids, rows.Cell(0, 1),
		{"##texture fill", "Picture", "Fill", "What happens when it is not as large as its texture"}, &Picture::Fill,
		fills);
	rows.Next();
}

void InterfaceDetails::DrawStroke(Rows& rows)
{
	if (AreTexts())
	{
		std::vector<EntityId> all = Texts(), ids = all;
		std::erase_if(ids, [&](EntityId id) { return Scene().TryGet<Label>(Scene().Find(id))->Outline <= 0; });
		if (ids.empty())
		{
			if (rows.Heading("Stroke", "##add stroke", Icon::Plus, "A line around the letters"))
				Hold(s_Click, [&] { Set(all, "Label", "Outline", Units(3)); });
			return;
		}
		if (rows.Heading("Stroke", "##remove stroke", Icon::Minus, "No line around the letters"))
			return Hold(s_Click, [&] { Set(ids, "Label", "Outline", 0); });
		DrawPaint(rows, PaintOf<Label>("stroke", "Label", "OutlineColor", &Label::OutlineColor, ids));
		NumberOf<Label>(ids, rows.Cell(0, 2), {"##stroke width", "Label", "Outline", "How wide the line is"},
			[](const Label& label) { return label.Outline; },
			{.Low = 0.5, .High = 100, .Step = 0.1, .Letter = "Width"});
		rows.Next();
		return;
	}
	static const std::string places[] = {"Inside", "Centre", "Outside"};
	const std::vector<EntityId> ids = Pictures([](const Picture& picture) { return picture.Border > 0; });
	if (ids.empty())
	{
		if (rows.Heading("Stroke", "##add stroke", Icon::Plus, "A line along its edge"))
			Hold(s_Click,
				[&]
				{
					Set(Pictures(), "Picture", "Border", Units(3));
					GivePictures(Json::MakeObject({{"IsFilled", false}, {"Border", Units(3)}}));
				});
		return;
	}
	if (rows.Heading("Stroke", "##remove stroke", Icon::Minus, "No line along its edge"))
		return Hold(s_Click, [&] { Set(ids, "Picture", "Border", 0); });
	DrawPaint(rows, PaintOf<Picture>("stroke", "Picture", "BorderColor", &Picture::BorderColor, ids));
	NumberOf<Picture>(ids, rows.Cell(0, 2), {"##stroke width", "Picture", "Border", "How wide the line is"},
		[](const Picture& picture) { return picture.Border; },
		{.Low = 0.5, .High = 1000, .Step = 0.2, .Letter = "Width"});
	ChoiceOf<Picture>(ids, rows.Cell(1, 2),
		{"##stroke place", "Picture", "BorderPlace", "On which side of its edge the line lies"}, &Picture::BorderPlace,
		places);
	rows.Next();
}

// --- effects ---

void InterfaceDetails::DrawEffects(Rows& rows)
{
	const auto axes = [&]<class T>(std::span<const EntityId> ids, const char* component, const char* field,
						  const char* name, vec2 T::* member)
	{
		for (int axis = 0; axis < 2; axis++)
			NumberOf<T>(ids, rows.Cell(axis, 2),
				{std::format("##{} {}", name, axis == 0 ? "x" : "y").c_str(), component,
					std::format("{}.{}", field, axis == 0 ? "x" : "y").c_str(),
					axis == 0 ? "How far it falls to the right" : "How far it falls down"},
				[member, axis](const T& one) { return (one.*member)[axis]; },
				{.Step = 0.5, .Axis = axis == 0 ? s_Colors.AxisX : s_Colors.AxisY, .Letter = axis == 0 ? "X" : "Y"});
		rows.Next();
	};
	if (AreTexts())
	{
		std::vector<EntityId> all = Texts(), ids = all;
		std::erase_if(
			ids, [&](EntityId id) { return Scene().TryGet<Label>(Scene().Find(id))->ShadowOffset == vec2(0); });
		if (rows.Heading("Effects", ids.empty() ? "##add effect" : nullptr, Icon::Plus, "A shadow behind the letters"))
			Hold(s_Click, [&] { Set(all, "Label", "ShadowOffset", ToJson(vec2(Units(3)))); });
		if (ids.empty())
			return;
		if (rows.Name("Drop Shadow", "##remove shadow", "Take the shadow away"))
			return Hold(s_Click, [&] { Set(ids, "Label", "ShadowOffset", ToJson(vec2(0))); });
		DrawPaint(rows, PaintOf<Label>("shadow", "Label", "ShadowColor", &Label::ShadowColor, ids));
		axes(ids, "Label", "ShadowOffset", "shadow", &Label::ShadowOffset);
		return;
	}
	const std::vector<EntityId> outer = Pictures([](const Picture& picture) { return picture.Shadow > 0; }),
								inner = Pictures([](const Picture& picture) { return picture.InnerShadow > 0; });
	const bool wantsMenu = rows.Heading("Effects", "##add effect", Icon::Plus, "Shadows and a glow");
	const ImVec2 below(ImGui::GetItemRectMin().x - Pixels(150), ImGui::GetItemRectMax().y + Pixels(2));
	if (wantsMenu)
		ImGui::OpenPopup("effects");
	if (BeginPopupMenu("effects", below))
	{
		DrawEffectsMenu();
		EndPopupMenu();
	}
	constexpr NumberLook soft{.Low = 0.5, .High = 1000, .Step = 0.5, .Letter = "Blur"};
	if (!outer.empty())
	{
		const bool isGlow = std::ranges::all_of(
			outer, [&](EntityId id) { return Scene().TryGet<Picture>(Scene().Find(id))->ShadowOffset == vec2(0); });
		if (rows.Name(isGlow ? "Glow" : "Drop Shadow", "##remove shadow", "Take it away"))
			return Hold(s_Click, [&] { Set(outer, "Picture", "Shadow", 0); });
		DrawPaint(rows, PaintOf<Picture>("shadow", "Picture", "ShadowColor", &Picture::ShadowColor, outer));
		axes(outer, "Picture", "ShadowOffset", "shadow", &Picture::ShadowOffset);
		NumberOf<Picture>(
			outer, rows.Cell(0, 2), {"##shadow blur", "Picture", "Shadow", "How soft its edge is"},
			[](const Picture& picture) { return picture.Shadow; }, soft);
		NumberOf<Picture>(outer, rows.Cell(1, 2),
			{"##shadow spread", "Picture", "ShadowSpread", "How much larger it is than what it belongs to"},
			[](const Picture& picture) { return picture.ShadowSpread; }, {.Step = 0.5, .Letter = "Spread"});
		rows.Next();
	}
	if (inner.empty())
		return;
	if (rows.Name("Inner Shadow", "##remove inner shadow", "Take it away"))
		return Hold(s_Click, [&] { Set(inner, "Picture", "InnerShadow", 0); });
	DrawPaint(rows, PaintOf<Picture>("inner shadow", "Picture", "InnerShadowColor", &Picture::InnerShadowColor, inner));
	axes(inner, "Picture", "InnerShadowOffset", "inner shadow", &Picture::InnerShadowOffset);
	NumberOf<Picture>(
		inner, rows.Cell(0, 2), {"##inner blur", "Picture", "InnerShadow", "How soft its edge is"},
		[](const Picture& picture) { return picture.InnerShadow; }, soft);
	rows.Next();
}

void InterfaceDetails::DrawEffectsMenu()
{
	const auto item = [&](const char* name, Icon icon, const char* note, Json values)
	{
		if (MenuItem(name, icon))
			Hold(s_Click,
				[&]
				{
					Json fields = values;
					fields.Set("IsFilled", false);
					Set(Pictures(), "Picture", std::move(values));
					GivePictures(std::move(fields));
				});
		Hint(note);
	};
	item("Drop Shadow", Icon::Layers, "It seems to float above what is behind it",
		Json::MakeObject({{"Shadow", Units(12)}, {"ShadowOffset", ToJson(vec2(0, Units(6)))}, {"ShadowSpread", 0},
			{"ShadowColor", ToJson(vec4(0, 0, 0, 0.5f))}}));
	item("Glow", Icon::Light, "Light around it",
		Json::MakeObject({{"Shadow", Units(24)}, {"ShadowOffset", ToJson(vec2(0))}, {"ShadowSpread", Units(4)},
			{"ShadowColor", ToJson(vec4(FromSrgb(vec3(0.35f, 0.68f, 1)), 0.9f))}}));
	item("Inner Shadow", Icon::Frame, "It seems to be cut into what is around it",
		Json::MakeObject({{"InnerShadow", Units(12)}, {"InnerShadowOffset", ToJson(vec2(0, Units(4)))},
			{"InnerShadowColor", ToJson(vec4(0, 0, 0, 0.5f))}}));
}

// --- text ---

void InterfaceDetails::DrawLetters(Rows& rows)
{
	const std::vector<EntityId> ids = Texts();
	if (ids.empty())
		return;
	static const std::string aligns[] = {"Left", "Middle", "Right"}, places[] = {"Top", "Middle", "Bottom"};
	const World& world = Scene();
	const auto labelOf = [&](EntityId id) -> const Label& { return *world.TryGet<Label>(world.Find(id)); };
	rows.Heading("Text");
	float cell = rows.Cell(0, 1);
	std::string words = labelOf(ids.back()).Text;
	const bool areOthers = std::ranges::any_of(ids, [&](EntityId id) { return labelOf(id).Text != words; });
	Hold(TextField("##text", words, cell, areOthers), [&] { Set(ids, "Label", "Text", words); });
	Hint("What is written there. A double click on it does the same on the Interface page");
	rows.Next();
	cell = rows.Cell(0, 1);
	AssetId font = labelOf(ids.back()).Font;
	const bool isMixed = std::ranges::any_of(ids, [&](EntityId id) { return labelOf(id).Font != font; });
	ImGui::PushID("font");
	if (m_FontField.Draw(m_Workspace, font, "Font", cell, {.IsMixed = isMixed, .None = "Inter"}))
		Hold(s_Click, [&] { Set(ids, "Label", "Font", ToJson(font)); });
	ImGui::PopID();
	rows.Next();
	NumberOf<Label>(ids, rows.Cell(0, 2), {"##text size", "Label", "Size", "How large the letters are"},
		[](const Label& label) { return label.Size; }, {.Low = 1, .High = 2000, .Step = 0.5, .Letter = "Size"});
	NumberOf<Label>(
		ids, rows.Cell(1, 2),
		{"##line height", "Label", "LineHeight", "From one line to the next, against the size of the letters"},
		[](const Label& label) { return label.LineHeight; },
		{.Low = 10, .High = 1000, .Step = 1, .Unit = "%", .IsWhole = true, .Letter = "Line"}, 100);
	rows.Next();
	ChoiceOf<Label>(ids, rows.Cell(0, 2), {"##text align", "Label", "Align", "Where its lines begin or end"},
		&Label::Align, aligns);
	ChoiceOf<Label>(ids, rows.Cell(1, 2),
		{"##text place", "Label", "Place", "Where it lies if there is more room than it needs"}, &Label::Place, places);
	rows.Next();
	NumberOf<Label>(ids, rows.Cell(0, 2),
		{"##letter spacing", "Label", "Spacing", "More room between letters, or less, in hundredths of their size"},
		[](const Label& label) { return label.Spacing; }, {.Step = 0.2, .Unit = "%", .Letter = "Spacing"});
	rows.Next();
	CheckOf<Label>(rows, ids, {"##wraps", "Label", "Wraps", "A line that is longer than its box goes on in the next"},
		&Label::Wraps, "Break long lines");
	CheckOf<Label>(rows, ids,
		{"##even digits", "Label", "HasEvenDigits", "For a number that changes, so that nothing jumps"},
		&Label::HasEvenDigits, "All digits as wide");
	if (AreTexts())
		return;
	// The words of a button have their colour here. All else about them is there when they are selected themselves.
	DrawPaint(rows, PaintOf<Label>("text colour", "Label", "Color", &Label::Color, ids));
}

} // namespace Engine::Editor::Ui
