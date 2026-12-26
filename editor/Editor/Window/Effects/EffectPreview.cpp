// The left of the page VFX: the effect as it plays, and below it the strip of time, in which each emitter has a bar for
// as long as it makes particles.
#include "Editor/Window/Effects/EffectsPanel.h"
#include "Editor/Window/ItemBook.h"
#include "Engine/Particles/ParticleProgram.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>

namespace Engine::Editor::Ui
{

namespace
{

constexpr float s_RulerHeight = 19, s_BarHeight = 13, s_MostBars = 66; // Of all the bars together.
constexpr double s_Pause = 0.5;                                        // It begins again a little after it is over.

double NiceSeconds(double least) // The next of 0.1, 0.2, 0.5, 1, 2, 5 ... seconds.
{
	double step = 0.1;
	for (int i = 0; i < 14 && step < least; i++)
		step *= i % 3 == 1 ? 2.5 : 2.0;
	return step;
}

float Stepped(float seconds) // Ctrl: as fine as the mouse.
{
	return ImGui::GetIO().KeyCtrl ? std::round(seconds * 1000) / 1000 : std::round(seconds * 20) / 20;
}

} // namespace

void EffectsPanel::DrawPreview(ImVec2 size)
{
	const ImVec2 at = ImGui::GetCursorScreenPos(), end(at.x + size.x, at.y + size.y);
	ImDrawList* list = ImGui::GetWindowDrawList();
	list->AddRectFilled(at, end, s_Colors.Panel);
	const auto count = static_cast<float>(m_Effect->Emitters.size());
	const float bars = std::min(count * Pixels(s_BarHeight), Pixels(s_MostBars)),
				time = size.y > Pixels(150) ? Pixels(s_RulerHeight) + bars + Pixels(count > 0 ? 6.0f : 0.0f) : 0;

	const ParticleSpan span = SpanOf(*m_Effect, {});
	const double all = span.Emission + span.Life + s_Pause;
	if (!m_IsHeld)
	{
		m_Seconds += static_cast<double>(ImGui::GetIO().DeltaTime) * m_Speed;
		if (std::isfinite(all) && m_Seconds > all)
			m_Seconds = 0;
		m_Workspace.StayAwake();
	}
	DrawPicture(at, {end.x, end.y - time});
	if (time > 0)
		DrawTime({at.x, end.y - time}, end);
	list->AddRectFilled({end.x - 1, at.y}, end, s_Colors.Line);
}

void EffectsPanel::DrawPicture(ImVec2 low, ImVec2 high)
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	const ImGuiIO& io = ImGui::GetIO();
	const float width = high.x - low.x, height = high.y - low.y;
	list->AddRectFilled(low, high, s_Colors.Well);
	if (m_Workspace.Frame.HasCard)
	{
		m_Pictures.Wish(m_Asset, m_Seconds, m_Look, uvec2(width, height));
		if (const ImTextureID picture = m_Pictures.Now(); picture != ImTextureID_Invalid)
			list->AddImage(picture, low, high);
	}

	// The buttons first: what is drawn first has the mouse first.
	const float each = Pixels(26), y = high.y - each - Pixels(5);
	float x = low.x + Pixels(5);
	const auto button = [&](const char* id, Icon icon, bool isOn, const char* hint, const char* keys)
	{
		ImGui::SetCursorScreenPos({x, y});
		x += each;
		return Button(id, icon, {.IsOn = isOn, .Width = each, .Height = each}, hint, keys);
	};
	if (button("##from start", Icon::ToStart, false, "From the beginning", "Home"))
		m_Seconds = 0;
	if (button("##hold effect", m_IsHeld ? Icon::Play : Icon::Pause, false, m_IsHeld ? "Go on" : "Hold it", "Space"))
		m_IsHeld = !m_IsHeld;
	ImGui::SetCursorScreenPos({x + Pixels(3), y + std::floor((each - FieldHeight()) / 2)});
	const float speed = Pixels(50);
	NumberField("##effect speed", m_Speed, {.Low = 0.05, .High = 4, .Step = 0.02, .HasBar = false, .Unit = "x"}, speed);
	Hint("How fast it is played here. Right-click: 1");
	if (ImGui::IsItemClicked(ImGuiMouseButton_Right))
		m_Speed = 1;
	x += speed + Pixels(10);
	const float from = x, floor = high.x - Pixels(5) - each;
	x = floor;
	if (button("##effect floor", Icon::Plane, m_Look.HasFloor, "A floor below it", nullptr))
		m_Look.HasFloor = !m_Look.HasFloor;
	TextIn(list, {from, y}, {floor - Pixels(6), y + each},
		m_Workspace.Frame.HasCard ? std::format("{:.1f} s, {} particles", m_Seconds, m_Pictures.Particles())
								  : std::format("{:.1f} s", m_Seconds),
		s_Colors.Dim);

	ImGui::SetCursorScreenPos(low);
	ImGui::InvisibleButton("effect preview", {width, std::max(y - low.y, 1.0f)});
	NameItem(ImGui::GetItemID(), "effect preview");
	if (ImGui::IsItemActive() && !ImGui::IsItemActivated()) // Else it would turn by what the mouse did before.
	{
		constexpr float turn = 2 * std::numbers::pi_v<float>;
		if (io.KeyShift)
			m_Look.Height = std::clamp(m_Look.Height + io.MouseDelta.y * m_Look.Away / height, -100.0f, 100.0f);
		else
		{
			m_Look.Yaw = std::remainder(m_Look.Yaw + io.MouseDelta.x * 0.011f / ThemeScale(), turn);
			m_Look.Pitch = std::clamp(m_Look.Pitch + io.MouseDelta.y * 0.011f / ThemeScale(), -1.45f, 1.45f);
		}
	}
	if (ImGui::IsItemHovered())
	{
		ImGui::SetItemKeyOwner(ImGuiKey_MouseWheelY);
		if (io.MouseWheel != 0)
			m_Look.Away = std::clamp(m_Look.Away * std::pow(0.88f, io.MouseWheel), 0.3f, 200.0f);
		if (ImGui::IsMouseDoubleClicked(0))
			m_Look = {.HasFloor = m_Look.HasFloor};
		ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
	}
	Hint("Drag to look from elsewhere, with Shift to look higher or lower; the wheel goes nearer, a double click back");
}

// --- the strip of time ---

double EffectsPanel::StretchOfTime() const
{
	if (m_Pull) // Else the bar would run away from the mouse.
		return m_Stretch;
	const ParticleSpan span = SpanOf(*m_Effect, {});
	if (std::isfinite(span.Emission))
		return std::max(span.Emission + span.Life, 0.5);
	// It goes on for ever, so the strip shows a stretch of it with some rounds, and then the next one.
	double longest = 0;
	for (const ParticleEmitter& emitter : m_Effect->Emitters)
		longest = std::max(longest, static_cast<double>(emitter.Delay) + 2 * static_cast<double>(emitter.Duration));
	return std::clamp(longest, 2.0, 60.0);
}

void EffectsPanel::DrawTime(ImVec2 low, ImVec2 high)
{
	ImDrawList* list = ImGui::GetWindowDrawList();
	const float ruler = Pixels(s_RulerHeight), margin = Pixels(8), left = low.x + margin,
				width = std::max(high.x - margin - left, 1.0f);
	const double stretch = StretchOfTime(), begin = m_Pull ? 0 : std::floor(m_Seconds / stretch) * stretch;
	m_Stretch = stretch;
	const auto toX = [&](double seconds) { return left + static_cast<float>((seconds - begin) / stretch) * width; };

	list->AddRectFilled(low, {high.x, low.y + ruler}, s_Colors.Header);
	ImGui::SetCursorScreenPos(low);
	ImGui::InvisibleButton("time of effect", {high.x - low.x, ruler});
	NameItem(ImGui::GetItemID(), "time of effect");
	if (ImGui::IsItemActive())
	{
		const double part = static_cast<double>((ImGui::GetIO().MousePos.x - left) / width);
		m_Seconds = begin + std::clamp(part, 0.0, 0.9999) * stretch;
		m_IsHeld = true;
	}
	Hint("Click or drag: the effect as it is at this time");

	const double step = NiceSeconds(static_cast<double>(Pixels(46) / width) * stretch);
	PushFace(Face::Plain, 13.5f);
	for (auto i = static_cast<int64_t>(std::ceil(begin / step - 1e-6)); double(i) * step <= begin + stretch; i++)
	{
		const float x = std::floor(toX(double(i) * step)) + 0.5f;
		list->AddLine({x, low.y + ruler - Pixels(5)}, {x, high.y}, s_Colors.Edge);
		TextIn(list, {x + Pixels(4), low.y}, {std::min(x + Pixels(46), high.x), low.y + ruler - Pixels(1)},
			std::format("{:g}", std::round(double(i) * step * 100) / 100), s_Colors.Dim);
	}
	PopFace();

	const size_t count = m_Effect->Emitters.size();
	const float top = low.y + ruler + Pixels(3), room = high.y - Pixels(3) - top;
	for (size_t i = 0; i < count; i++)
	{
		const float from = top + room * float(i) / float(count), to = top + room * float(i + 1) / float(count);
		DrawBar(i, {left, from}, {left + width, to}, to - from >= Pixels(6));
	}
	// Where it is now.
	const float x = std::floor(std::clamp(toX(m_Seconds), left, left + width)) + 0.5f;
	list->AddLine({x, low.y}, {x, high.y}, s_Colors.AccentHot, Pixels(1.4f));
	list->AddTriangleFilled({x - Pixels(4), low.y}, {x + Pixels(4), low.y}, {x, low.y + Pixels(6)}, s_Colors.AccentHot);
}

void EffectsPanel::DrawBar(size_t index, ImVec2 low, ImVec2 high, bool isTall)
{
	const ParticleEmitter& emitter = m_Effect->Emitters[index];
	ImDrawList* list = ImGui::GetWindowDrawList();
	const float width = high.x - low.x, gap = isTall ? Pixels(1) : 0;
	const double begin = m_Pull ? 0 : std::floor(m_Seconds / m_Stretch) * m_Stretch;
	const auto toX = [&](double seconds) { return low.x + static_cast<float>((seconds - begin) / m_Stretch) * width; };

	ImGui::SetCursorScreenPos(low);
	const std::string name = std::format("bar {}", index);
	ImGui::InvisibleButton(name.c_str(), {width, std::max(high.y - low.y, 1.0f)});
	NameItem(ImGui::GetItemID(), name.c_str());
	const bool isHovered = ImGui::IsItemHovered(), isActive = ImGui::IsItemActive();
	if (ImGui::IsItemActivated())
		ChooseShown({.What = Part::Emitter, .Emitter = index});
	PullBar(index, low.x, width);
	if (isHovered && !m_Pull)
		Hint(std::format("{}\nDrag: its Delay. The end of the bar: its Duration", emitter.Name));

	const bool isChosen = m_Chosen.What != Part::Effect && m_Chosen.Emitter == index;
	const ImU32 color = Fade(isChosen                ? s_Colors.Accent
							 : isHovered || isActive ? s_Colors.Dim
													 : s_Colors.EdgeHot,
		emitter.IsOn ? 1.0f : 0.35f);
	const double duration = static_cast<double>(std::max(emitter.Duration, 0.02f)),
				 delay = static_cast<double>(emitter.Delay);
	const auto bar = [&](double from, double to, ImU32 fill)
	{
		const float x = std::max(toX(from), low.x), end = std::min(toX(to), high.x);
		if (end > x)
			list->AddRectFilled(
				{x, low.y + gap}, {std::max(end, x + 1), high.y - gap}, fill, Pixels(isTall ? 2.0f : 0.0f));
	};
	const bool areApart = static_cast<double>(width) * duration / m_Stretch > 4;
	if (emitter.Loops && !areApart)
		bar(delay, begin + m_Stretch, color);
	else
	{
		const double seam = m_Stretch / static_cast<double>(width);
		auto round = emitter.Loops ? std::max(static_cast<int64_t>((begin - delay) / duration), int64_t(0)) : 0;
		do
		{
			const double from = delay + double(round) * duration;
			if (from > begin + m_Stretch)
				break;
			bar(from, from + duration - (emitter.Loops ? seam : 0), round == 0 ? color : Fade(color, 0.6f));
			for (const ParticleBurst& burst : emitter.Bursts)
				for (int i = 0; i < std::min(burst.Times, 100); i++)
				{
					const double at = double(burst.At) + double(i) * double(burst.Every);
					const float x = std::floor(toX(from + at)) + 0.5f;
					if (at <= duration && x >= low.x && x <= high.x)
						list->AddLine({x, low.y}, {x, high.y}, Fade(s_Colors.Bright, emitter.IsOn ? 0.9f : 0.4f));
				}
			round++;
		} while (emitter.Loops);
	}
	if (!emitter.Loops && index < m_Tails.size()) // What it made is still in the air.
		bar(delay + duration, delay + duration + static_cast<double>(m_Tails[index]), Fade(color, 0.28f));
}

// The first round of an emitter, in which the mouse takes hold of its end or of all of it.
void EffectsPanel::PullBar(size_t index, float left, float width)
{
	const ParticleEmitter& emitter = m_Effect->Emitters[index];
	const float mouse = ImGui::GetIO().MousePos.x, perSecond = width / static_cast<float>(m_Stretch);
	const bool isFirst = m_Pull || m_Seconds < m_Stretch; // Else the strip shows a later stretch.
	const float from = left + emitter.Delay * perSecond, to = from + emitter.Duration * perSecond, near = Pixels(5);
	const bool isAtEnd = std::abs(mouse - to)<near, isOn = mouse> from - near && mouse < to + near;
	if (!m_Pull && isFirst && CanEdit() && isOn && ImGui::IsItemHovered())
	{
		ImGui::SetMouseCursor(isAtEnd ? ImGuiMouseCursor_ResizeEW : ImGuiMouseCursor_Hand);
		if (ImGui::IsItemActivated())
			m_Pull = Pull{
				.Emitter = index, .IsEnd = isAtEnd, .Before = isAtEnd ? emitter.Duration : emitter.Delay, .At = mouse};
	}
	if (!m_Pull || m_Pull->Emitter != index)
		return;
	const Pull pull = *m_Pull;
	const char* const field = pull.IsEnd ? "Duration" : "Delay";
	const float now = pull.IsEnd ? emitter.Duration : emitter.Delay;
	const auto set = [&](float value, bool isDone)
	{
		Json values = Json::MakeObject();
		if (value != now)
			values.Set(std::format("Emitters[{}].{}", index, field), value);
		Set(std::move(values), isDone);
	};
	ImGui::SetMouseCursor(pull.IsEnd ? ImGuiMouseCursor_ResizeEW : ImGuiMouseCursor_Hand);
	if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || !CanEdit())
	{
		m_Pull.reset();
		set(pull.Before, true);
		ImGui::ClearActiveID();
		return;
	}
	const bool hasMoved = std::abs(mouse - pull.At) > Pixels(2) || now != pull.Before;
	const float wanted =
		hasMoved ? std::clamp(Stepped(pull.Before + (mouse - pull.At) / perSecond), pull.IsEnd ? 0.05f : 0.0f, 3600.0f)
				 : pull.Before;
	const bool isDone = !ImGui::IsItemActive();
	if (wanted != now || isDone)
		set(wanted, isDone);
	if (isDone)
		m_Pull.reset();
	else if (hasMoved)
		ImGui::SetTooltip("%s", std::format("{} {:g} s", field, wanted).c_str());
}

} // namespace Engine::Editor::Ui
