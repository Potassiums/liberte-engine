#include "Engine/Interface/InterfaceLayout.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace Engine
{

namespace
{

constexpr float ToRadians = 0.01745329252f;

struct Node // A Box while it is being worked out.
{
	Entity Source = Entity::None;
	int Parent = -1; // -1: the Canvas.
	const Box* Component = nullptr;
	const Label* Writing = nullptr;
	const Stack* Children = nullptr; // Not null: it puts the boxes in it into lines.
	bool IsShown = true;
	bool IsInStack = false;
	vec2 Low{0.0f}, Size{0.0f}, Needed{0.0f};
	std::vector<uint32_t> Stacked; // Those that its Stack puts somewhere.
	std::shared_ptr<const TextLines> Text;
};

// Goes over what lies below a Canvas: first how wide everything wants to be, from the inside out, then how wide it is,
// from the outside in, and then the same for heights, because the height of a text follows from its width.
class Worker
{
public:
	Worker(const World& world, TextBook& texts)
		: m_World(world),
		  m_Boxes(world),
		  m_Labels(world),
		  m_Stacks(world),
		  m_Texts(texts)
	{
	}

	std::vector<Node> Run(Entity top, vec2 room)
	{
		m_Nodes.clear();
		if (m_World.Has<Canvas>(top))
			Collect(top, -1, false, true);
		else
			AddBox(top, -1, false, true);
		for (size_t i = m_Nodes.size(); i-- > 0;)
			FindNeed(m_Nodes[i], 0);
		for (Node& node : m_Nodes)
			Settle(node, 0, room);
		for (size_t i = m_Nodes.size(); i-- > 0;)
			FindNeed(m_Nodes[i], 1);
		for (Node& node : m_Nodes)
			Settle(node, 1, room);
		return std::move(m_Nodes);
	}

private:
	void Collect(Entity entity, int parent, bool isStack, bool isShown)
	{
		for (const Entity child : m_World.ChildrenOf(entity))
		{
			if (m_World.Has<Canvas>(child))
				continue; // That one is by itself.
			if (m_Boxes.TryGet(child))
				AddBox(child, parent, isStack, isShown);
			else
				Collect(child, parent, false, isShown); // It is where its parent is, and so is what is in it.
		}
	}

	void AddBox(Entity entity, int parent, bool isStack, bool isShown)
	{
		const auto number = static_cast<int>(m_Nodes.size());
		Node node;
		node.Source = entity;
		node.Parent = parent;
		node.Component = m_Boxes.TryGet(entity);
		node.Writing = m_Labels.TryGet(entity);
		node.Children = m_Stacks.TryGet(entity);
		node.IsShown = isShown && node.Component->IsShown;
		node.IsInStack = isStack;
		const bool isLine = node.Children != nullptr, isNowShown = node.IsShown, takesRoom = node.Component->IsShown;
		m_Nodes.push_back(std::move(node));
		if (isStack && takesRoom)
			m_Nodes[static_cast<size_t>(parent)].Stacked.push_back(static_cast<uint32_t>(number));
		Collect(entity, number, isLine, isNowShown);
	}

	static bool Fits(const Box& box, int axis) { return axis == 0 ? FitsWidth(box.Fits) : FitsHeight(box.Fits); }

	struct Lines // The children of a Stack.
	{
		bool IsAlong = false; // This direction is the one that the lines go.
		size_t PerLine = 1;
		size_t Count = 0;
	};
	static Lines LinesOf(const Node& node, int axis)
	{
		Lines lines;
		lines.IsAlong = (node.Children->Direction == StackDirection::Row) == (axis == 0);
		lines.PerLine = node.Children->PerLine > 0 ? static_cast<size_t>(node.Children->PerLine)
												   : std::max<size_t>(node.Stacked.size(), 1);
		lines.Count = (node.Stacked.size() + lines.PerLine - 1) / lines.PerLine;
		return lines;
	}

	// How large it would be if nothing was around it. The Need of what is in it is known already.
	void FindNeed(Node& node, int axis)
	{
		const Box& box = *node.Component;
		node.Needed[axis] = std::max(box.Size[axis], 0.0f);
		if (!Fits(box, axis))
			return;
		float need = -1;
		if (node.Children)
		{
			const Lines lines = LinesOf(node, axis);
			const float gap = node.Children->Gap;
			need = 0;
			for (size_t line = 0; line < lines.Count; line++)
			{
				float size = 0;
				const size_t first = line * lines.PerLine, end = std::min(first + lines.PerLine, node.Stacked.size());
				for (size_t i = first; i < end; i++)
				{
					const float child = m_Nodes[node.Stacked[i]].Needed[axis];
					size = lines.IsAlong ? size + child + (i > first ? gap : 0) : std::max(size, child);
				}
				need = lines.IsAlong ? std::max(need, size) : need + size + (line > 0 ? gap : 0);
			}
			need += node.Children->Padding[axis] * 2;
		}
		if (node.Writing)
		{
			// Its width is settled when its height is asked for.
			node.Text = m_Texts.Get(*node.Writing, axis == 0 ? std::numeric_limits<float>::infinity() : node.Size.x);
			need = std::max(need, node.Text->Size[axis]);
		}
		if (need >= 0)
			node.Needed[axis] = need;
	}

	// Where it lies in what is around it, which is settled already. One in a Stack got its place from there.
	void Settle(Node& node, int axis, vec2 room)
	{
		if (!node.IsInStack || !node.Component->IsShown)
		{
			const vec2 around = node.Parent < 0 ? room : m_Nodes[static_cast<size_t>(node.Parent)].Size;
			Box box = *node.Component;
			box.Size[axis] = node.Needed[axis];
			const auto [low, size] = RectOf(box, around);
			node.Low[axis] = low[axis];
			node.Size[axis] = size[axis];
		}
		if (node.Children)
			SettleLines(node, axis);
	}

	void SettleLines(const Node& node, int axis)
	{
		const Stack& stack = *node.Children;
		const Lines lines = LinesOf(node, axis);
		const float begin = stack.Padding[axis], room = std::max(node.Size[axis] - 2 * begin, 0.0f);
		if (lines.IsAlong)
		{
			for (size_t line = 0; line < lines.Count; line++)
				SettleAlong(std::span(node.Stacked)
								.subspan(line * lines.PerLine)
								.first(std::min(lines.PerLine, node.Stacked.size() - line * lines.PerLine)),
					stack, axis, begin, room);
			return;
		}
		float at = begin;
		for (size_t line = 0; line < lines.Count; line++)
		{
			const std::span<const uint32_t> those =
				std::span(node.Stacked)
					.subspan(line * lines.PerLine)
					.first(std::min(lines.PerLine, node.Stacked.size() - line * lines.PerLine));
			float size = 0;
			for (const uint32_t child : those)
				size = std::max(size, m_Nodes[child].Needed[axis]);
			if (lines.Count == 1) // It has all the room there is.
				size = room;
			for (const uint32_t child : those)
			{
				Node& box = m_Nodes[child];
				box.Size[axis] = stack.Align == StackAlign::Stretched ? size : box.Needed[axis];
				const float share = stack.Align == StackAlign::Middle ? 0.5f
									: stack.Align == StackAlign::End  ? 1.0f
																	  : 0.0f;
				box.Low[axis] = at + (size - box.Size[axis]) * share;
			}
			at += size + stack.Gap;
		}
	}

	void SettleAlong(std::span<const uint32_t> children, const Stack& stack, int axis, float begin, float room)
	{
		float used = stack.Gap * float(children.size() - 1), growing = 0;
		for (const uint32_t child : children)
		{
			used += m_Nodes[child].Needed[axis];
			growing += std::max(m_Nodes[child].Component->Grow, 0.0f);
		}
		const float left = room - used;
		float at = begin, between = stack.Gap;
		if (growing <= 0 || left <= 0)
		{
			if (stack.Spread == StackSpread::Middle)
				at += left / 2;
			else if (stack.Spread == StackSpread::End)
				at += left;
			else if (stack.Spread == StackSpread::Apart && children.size() > 1 && left > 0)
				between += left / float(children.size() - 1);
		}
		for (const uint32_t child : children)
		{
			Node& box = m_Nodes[child];
			box.Size[axis] = box.Needed[axis];
			if (growing > 0 && left > 0)
				box.Size[axis] += left * std::max(box.Component->Grow, 0.0f) / growing;
			box.Low[axis] = at;
			at += box.Size[axis] + between;
		}
	}

	const World& m_World;
	World::Lookup<Box> m_Boxes;
	World::Lookup<Label> m_Labels;
	World::Lookup<Stack> m_Stacks;
	TextBook& m_Texts;
	std::vector<Node> m_Nodes; // Each after the one it lies in.
};

struct Top // What an interface begins with.
{
	Entity At = Entity::None; // With a Canvas, or a Box that has neither above it.
	const Canvas* Component = nullptr;
	int Layer = 0;
};

std::vector<Top> FindTops(const World& world)
{
	std::vector<Top> tops;
	const bool hasCanvases = world.HasAny<Canvas>();
	const World::Lookup<Canvas> canvases(world);
	const World::Lookup<Box> boxes(world);
	if (hasCanvases)
		world.Each<Canvas>(
			[&](Entity entity, const Canvas& canvas) { tops.push_back({entity, &canvas, canvas.Layer}); });
	world.Each<Box>(
		[&](Entity entity, const Box&)
		{
			if (canvases.TryGet(entity))
				return;
			for (Entity above = world.ParentOf(entity); above != Entity::None; above = world.ParentOf(above))
				if (canvases.TryGet(above) || boxes.TryGet(above))
					return;
			tops.push_back({entity, nullptr, 0});
		});
	if (tops.size() < 2)
		return tops;
	std::unordered_map<Entity, size_t> order;
	for (size_t i = 0; const World::OutlineEntry& entry : world.Outline())
		order[entry.At] = i++;
	std::ranges::sort(tops, [&](const Top& one, const Top& other)
		{ return one.Layer != other.Layer ? one.Layer < other.Layer : order[one.At] < order[other.At]; });
	return tops;
}

FlatPlace TurnOf(const Box& box, vec2 low, vec2 size, float extraScale)
{
	const float angle = box.Turn * ToRadians;
	// Exactly upright when it is not turned, so that its edges can lie exactly on pixels.
	const float sine = box.Turn == 0 ? 0 : std::sin(angle), cosine = box.Turn == 0 ? 1 : std::cos(angle);
	const vec2 scale = box.Scale * extraScale;
	FlatPlace place;
	place.X = vec2(cosine, sine) * scale.x;
	place.Y = vec2(-sine, cosine) * scale.y;
	const vec2 pivot = box.Pivot * size;
	place.At = low + pivot - place.Turned(pivot);
	return place;
}

} // namespace

std::vector<Entity> InterfaceTops(const World& world)
{
	std::vector<Entity> entities;
	for (const Top& top : FindTops(world))
		entities.push_back(top.At);
	return entities;
}

std::optional<FlatPlace> FlatPlace::Inverse() const
{
	const float area = X.x * Y.y - X.y * Y.x;
	if (!(std::abs(area) > 1e-12f))
		return {};
	FlatPlace back;
	back.X = vec2(Y.y, -X.y) / area;
	back.Y = vec2(-Y.x, X.x) / area;
	back.At = -back.Turned(At);
	return back;
}

bool BoxPlace::Contains(vec2 pixel) const
{
	const std::optional<FlatPlace> back = Place.Inverse();
	if (!back)
		return false;
	const vec2 at = (*back)(pixel);
	return at.x >= 0 && at.y >= 0 && at.x < Size.x && at.y < Size.y;
}

const BoxPlace* InterfaceLayout::Find(Entity entity) const
{
	const auto found = std::ranges::find(Boxes, entity, &BoxPlace::Source);
	return found == Boxes.end() ? nullptr : &*found;
}

bool InterfaceLayout::IsSeen(const BoxPlace& box, vec2 pixel) const
{
	if (!box.Contains(pixel))
		return false;
	for (int clip = box.Clip; clip >= 0; clip = Boxes[static_cast<size_t>(clip)].Clip)
		if (!Boxes[static_cast<size_t>(clip)].Contains(pixel))
			return false;
	return true;
}

float UnitOf(const Canvas& canvas, vec2 pixels)
{
	const float unit = std::min(pixels.x / std::max(canvas.Size.x, 1.0f), pixels.y / std::max(canvas.Size.y, 1.0f));
	return canvas.HasWholeSteps && unit >= 1 ? std::floor(unit) : std::max(unit, 1e-6f);
}

std::pair<vec2, vec2> RectOf(const Box& box, vec2 room)
{
	const AnchorSides sides = SidesOf(box.Anchor);
	vec2 size = glm::max(box.Size, vec2(0)), low = (room - size) * sides.At + box.Position;
	if (sides.IsStretchedX)
	{
		low.x = box.Left;
		size.x = std::max(room.x - box.Left - box.Right, 0.0f);
	}
	if (sides.IsStretchedY)
	{
		low.y = box.Top;
		size.y = std::max(room.y - box.Top - box.Bottom, 0.0f);
	}
	return {low, size};
}

Box Placed(Box box, vec2 room, vec2 low, vec2 size)
{
	const AnchorSides sides = SidesOf(box.Anchor);
	const vec2 position = low - (room - size) * sides.At;
	if (sides.IsStretchedX)
	{
		box.Left = low.x;
		box.Right = room.x - low.x - size.x;
	}
	else
	{
		box.Position.x = position.x;
		box.Size.x = size.x;
	}
	if (sides.IsStretchedY)
	{
		box.Top = low.y;
		box.Bottom = room.y - low.y - size.y;
	}
	else
	{
		box.Position.y = position.y;
		box.Size.y = size.y;
	}
	return box;
}

InterfaceLayout LayOut(const World& world, TextBook& texts, vec2 pixels, const LayoutOptions& options)
{
	InterfaceLayout layout;
	layout.Pixels = pixels;
	const FlatPlace paper = options.Paper.value_or(FlatPlace());
	layout.CutLow = paper(vec2(0));
	layout.CutHigh = paper(pixels);
	if (!world.HasAny<Box>() && !world.HasAny<Canvas>() && options.Only == Entity::None)
		return layout;
	static const Canvas Usual;
	std::vector<Top> tops;
	if (options.Only != Entity::None)
		tops.push_back({options.Only, world.TryGet<Canvas>(options.Only)});
	else
		tops = FindTops(world);

	const World::Lookup<Picture> pictures(world);
	const World::Lookup<Button> buttons(world);
	Worker worker(world, texts);
	for (const Top& top : tops)
	{
		if (options.Only == Entity::None && top.Component && !top.Component->IsShown)
			continue;
		const Canvas& canvas = top.Component ? *top.Component : Usual;
		const float unit = UnitOf(canvas, pixels);
		CanvasPlace place;
		place.Source = top.Component ? top.At : Entity::None;
		place.Component = top.Component;
		place.Room = pixels / unit;
		place.Place = FlatPlace{vec2(unit, 0), vec2(0, unit), vec2(0)};
		if (options.Paper)
			place.Place = *options.Paper * place.Place;
		place.First = static_cast<uint32_t>(layout.Boxes.size());
		const auto canvasNumber = static_cast<uint32_t>(layout.Canvases.size());

		std::vector<Node> nodes = worker.Run(top.At, place.Room);
		for (Node& node : nodes)
		{
			BoxPlace box;
			box.Source = node.Source;
			box.Canvas = canvasNumber;
			box.Low = node.Low;
			box.Size = node.Size;
			box.IsShown = node.IsShown;
			box.IsInStack = node.IsInStack;
			box.Component = node.Component;
			box.Fill = pictures.TryGet(node.Source);
			box.Writing = node.Writing;
			box.Pressable = buttons.TryGet(node.Source);
			box.Frame = box.Fill ? box.Fill->Frame : 0;
			FlatPlace around = place.Place;
			if (node.Parent >= 0)
			{
				box.Parent = static_cast<int>(place.First) + node.Parent;
				const BoxPlace& parent = layout.Boxes[static_cast<size_t>(box.Parent)];
				around = parent.Place;
				box.Tint = parent.Tint;
				box.Clip = parent.Component->Clips ? box.Parent : parent.Clip;
			}
			float scale = 1;
			if (const Button* button = box.Pressable)
			{
				ButtonLook look;
				look.Disabled = button->IsEnabled ? 0.0f : 1.0f;
				if (options.Looks)
					if (const auto found = options.Looks->find(node.Source); found != options.Looks->end())
						look = found->second;
				vec4 tint = glm::mix(vec4(1), button->ChosenColor, look.Chosen);
				tint = glm::mix(tint, button->PressedColor, look.Pressed);
				tint = glm::mix(tint, button->DisabledColor, look.Disabled);
				box.Tint *= tint;
				scale = glm::mix(glm::mix(1.0f, button->ChosenScale, look.Chosen), button->PressedScale, look.Pressed);
				const int frame = look.Disabled >= 0.5f  ? button->DisabledFrame
								  : look.Pressed >= 0.5f ? button->PressedFrame
								  : look.Chosen >= 0.5f  ? button->ChosenFrame
														 : -1;
				if (frame >= 0)
					box.Frame = frame;
			}
			box.Tint.a *= std::clamp(node.Component->Opacity, 0.0f, 1.0f);
			box.Place = around * TurnOf(*node.Component, node.Low, node.Size, scale);
			if (node.Writing)
				box.Text = texts.Get(*node.Writing, node.Size.x);
			layout.Boxes.push_back(std::move(box));
		}
		place.Count = static_cast<uint32_t>(layout.Boxes.size()) - place.First;
		layout.Canvases.push_back(place);
	}
	return layout;
}

} // namespace Engine
