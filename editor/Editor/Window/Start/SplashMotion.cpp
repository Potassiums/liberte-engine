#include "Editor/Window/Start/SplashMotion.h"

#include <algorithm>
#include <array>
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

// How long it stays when everything is there.
constexpr float s_HoldSeconds = 0.5f;
constexpr float s_FinishSeconds = 0.2f; // Of these, for the lines that are still missing. The rest is the eye's.
constexpr float s_SwingSeconds = 0.22f, s_FallSeconds = 0.43f;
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
	{
		m_InStep = 0;
		m_ReadyFrom = m_Share;
	}
	m_HasBegun = true;
	m_Progress = std::move(progress);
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

SplashMoment SplashMotion::Move(float seconds)
{
	m_InStep += seconds;
	SplashMoment moment{.Step = LookOf(m_Progress.Step).Name, .Count = m_Progress.Detail};
	if (m_Progress.All > 0)
		moment.Count = std::format("{} of {}", Separated(m_Progress.Done), Separated(m_Progress.All));

	if (m_Progress.Step == LoadStep::Ready)
	{
		const float since = m_IsStill ? s_HoldSeconds : m_InStep;
		m_Share = std::lerp(m_ReadyFrom, 1.0f, std::min(since / s_FinishSeconds, 1.0f));
		moment.Glow = Smooth(std::clamp((since - s_FinishSeconds) / (s_HoldSeconds - s_FinishSeconds), 0.0f, 1.0f));
	}
	else
	{
		const float nearer = m_IsStill ? 1 : 1 - std::exp(-8 * seconds);
		m_Share = std::max(m_Share, m_Share + (Goal() - m_Share) * nearer);
	}
	moment.Share = m_Share;
	return moment;
}

SplashPlace SplashMotion::Place() const
{
	if (!IsLeaving())
		return {};
	// Up a little before it goes, as somebody does who is about to jump, and then ever faster. It stands still for a
	// moment in between.
	const float leaving = m_InStep - s_HoldSeconds;
	if (leaving < s_SwingSeconds)
		return {.Down = -s_SwingPoints * Smooth(leaving / s_SwingSeconds)};
	const float fallen = std::min((leaving - s_SwingSeconds) / s_FallSeconds, 1.0f);
	return {.Down = -s_SwingPoints + s_FallPoints * fallen * fallen,
		.Opacity = 1 - Smooth(std::clamp((fallen - 0.25f) / 0.75f, 0.0f, 1.0f))};
}

bool SplashMotion::IsLeaving() const
{
	return m_Progress.Step == LoadStep::Ready && !m_IsStill && m_InStep > s_HoldSeconds;
}

bool SplashMotion::IsOver() const
{
	return m_Progress.Step == LoadStep::Ready &&
		   (m_IsStill || m_InStep >= s_HoldSeconds + s_SwingSeconds + s_FallSeconds);
}

} // namespace Engine::Editor::Ui
