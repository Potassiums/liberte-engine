#include "Editor/Window/Start/SplashMotion.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <format>

namespace Engine::Editor::Ui
{

namespace
{

struct StepLook
{
	const char* Name; // None may be longer than "Opening the scene": there is no more room.
	float End;        // The share at which the next one begins, by how long each of them takes.
};
constexpr std::array<StepLook, 6> s_Steps{{{"Starting graphics", 0.3f}, {"Preparing shaders", 0.45f},
	{"Loading plugins", 0.5f}, {"Loading assets", 0.92f}, {"Opening the scene", 1}, {"Ready", 1}}};

constexpr float s_GrowSeconds = 2.2f; // For all of the lines. Loading may take longer, but they never grow faster.
constexpr float s_GlowSeconds = 0.55f,
				s_LitSeconds = 0.75f; // Until the eye is as bright as it gets, and until it goes.
constexpr float s_SwingSeconds = 0.3f, s_FallSeconds = 0.55f;
constexpr float s_SwingPoints = 16, s_FallPoints = 130;

float Smooth(float x)
{
	return x * x * (3 - 2 * x);
}

const StepLook& LookOf(LoadStep step)
{
	return s_Steps[static_cast<size_t>(step)];
}

float BeginOf(LoadStep step)
{
	return step == LoadStep::Graphics ? 0 : s_Steps[static_cast<size_t>(step) - 1].End;
}

std::string Separated(size_t number)
{
	std::string text = std::to_string(number);
	for (size_t at = text.size(); at > 3;)
		text.insert(at -= 3, ",");
	return text;
}

} // namespace

void SplashMotion::Follow(LoadProgress progress)
{
	if (!m_HasBegun)
		m_Share = BeginOf(progress.Step);
	if (!m_HasBegun || progress.Step != m_Progress.Step)
		m_InStep = 0;
	m_HasBegun = true;
	m_Heard[static_cast<size_t>(progress.Step)] = progress;
	m_Progress = std::move(progress);
}

void SplashMotion::Skip()
{
	m_IsSkipped = true;
}

float SplashMotion::Goal() const
{
	const float begin = BeginOf(m_Progress.Step), end = LookOf(m_Progress.Step).End;
	float done = 0;
	if (m_Progress.All > 0)
		done = std::min(float(m_Progress.Done) / float(m_Progress.All), 1.0f);
	else if (!m_IsStill)
		done = 0.8f * (1 - std::exp(-m_InStep)); // Ever slower, so that it never stands and never arrives too early.
	return begin + (end - begin) * done;
}

void SplashMotion::Grow(float seconds)
{
	if (m_IsStill)
	{
		m_Share = std::max(m_Share, Goal());
		return;
	}
	const float nearer = m_Progress.Step == LoadStep::Ready ? 1 : 1 - std::exp(-8 * seconds);
	const float most = m_IsSkipped ? 1 : seconds / s_GrowSeconds;
	m_Share += std::clamp((Goal() - m_Share) * nearer, 0.0f, most);
}

SplashMoment SplashMotion::Move(float seconds)
{
	m_InStep += seconds;
	const bool isReady = m_Progress.Step == LoadStep::Ready;
	if (isReady && !m_IsStill && (m_IsSkipped || m_Lit >= s_LitSeconds))
		m_Leaving += seconds;
	else if (isReady && m_Share >= 1)
		m_Lit += seconds;
	else
		Grow(seconds);
	return Describe();
}

SplashMoment SplashMotion::Describe() const
{
	// The words go with the lines. While these are behind, it is told once more what has been done meanwhile.
	const LoadProgress* told = nullptr;
	for (const std::optional<LoadProgress>& heard : m_Heard)
	{
		if (!heard || heard->Step > m_Progress.Step)
			continue;
		// Not every start has all steps. The next one there is begins where the one before ends.
		const float from = told ? LookOf(told->Step).End : 0;
		if (!told || m_IsStill || from <= m_Share)
			told = &*heard;
	}
	assert(told); // Follow comes first.
	SplashMoment moment{.Step = LookOf(told->Step).Name, .Count = told->Detail, .Share = m_Share};
	if (told->All > 0)
	{
		const float begin = BeginOf(told->Step), drawn = (m_Share - begin) / (LookOf(told->Step).End - begin);
		const auto most = static_cast<size_t>(std::ceil(std::clamp(drawn, 0.0f, 1.0f) * float(told->All)));
		moment.Count = std::format(
			"{} of {}", Separated(m_IsStill ? told->Done : std::min(told->Done, most)), Separated(told->All));
	}
	if (m_Progress.Step == LoadStep::Ready && m_Share >= 1)
		moment.Glow = m_IsStill ? 1 : Smooth(std::min(m_Lit / s_GlowSeconds, 1.0f));
	return moment;
}

SplashPlace SplashMotion::Place() const
{
	// Up a little before it goes, as somebody does who is about to jump, and then ever faster. It stands still for a
	// moment in between.
	if (m_Leaving < s_SwingSeconds)
		return {.Down = -s_SwingPoints * Smooth(m_Leaving / s_SwingSeconds)};
	const float fallen = std::min((m_Leaving - s_SwingSeconds) / s_FallSeconds, 1.0f);
	return {.Down = -s_SwingPoints + s_FallPoints * fallen * fallen,
		.Opacity = 1 - Smooth(std::clamp((fallen - 0.25f) / 0.75f, 0.0f, 1.0f))};
}

bool SplashMotion::IsOver() const
{
	return m_Progress.Step == LoadStep::Ready && (m_IsStill || m_Leaving >= s_SwingSeconds + s_FallSeconds);
}

} // namespace Engine::Editor::Ui
