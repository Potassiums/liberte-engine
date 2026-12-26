#include "Engine/Particles/ParticleProgram.h"

#include "Engine/Core/Text.h"

#include <algorithm>
#include <cassert>
#include <cmath>

namespace Engine
{

// --- parameters ---

ParticleParameters::ParticleParameters(const ParticleEffect& effect, const std::vector<ParticleParameterValue>& own)
	: m_Effect(effect),
	  m_Own(own)
{
}

std::optional<vec4> ParticleParameters::Find(const std::string& name) const
{
	const ParticleParameter* parameter = m_Effect.FindParameter(name);
	if (!parameter)
		return std::nullopt;
	for (const ParticleParameterValue& own : m_Own)
		if (IsSameName(own.Name, name))
			return parameter->Kind == ParticleParameterKind::Number ? vec4(own.X) : own.AsVec4();
	return parameter->Start();
}

float ParticleParameters::Number(const std::string& name) const
{
	return Find(name).value_or(vec4(1)).x;
}

vec3 ParticleParameters::Vector(const std::string& name) const
{
	return vec3(Find(name).value_or(vec4(0)));
}

vec4 ParticleParameters::Color(const std::string& name) const
{
	return Find(name).value_or(vec4(1));
}

// --- values ---

namespace
{

// Straight from one key to the next, and level before the first and after the last.
template <class T, class Key>
T Along(const std::vector<Key>& keys, float at, T without)
{
	if (keys.empty())
		return without;
	const auto next = std::ranges::upper_bound(keys, at, {}, &Key::At);
	if (next == keys.begin())
		return keys.front().Value;
	if (next == keys.end())
		return keys.back().Value;
	const Key& last = *(next - 1);
	const float part = (at - last.At) / (next->At - last.At);
	return last.Value + (next->Value - last.Value) * part;
}

class InputPacker : public ParticleInputs
{
public:
	InputPacker(const ParticleParameters& parameters, PackedParticles& into)
		: m_Parameters(parameters),
		  m_Into(into)
	{
	}
	PackedParticleInput Pack(const ParticleNumber& value) override
	{
		return Pack(
			value, [](float number) { return vec4(number); }, 1.0f, true,
			[&] { return m_Parameters.Number(value.Parameter); });
	}
	PackedParticleInput Pack(const ParticleVector& value) override
	{
		return Pack(
			value, [](vec3 vector) { return vec4(vector, 0); }, vec3(0), false,
			[&] { return m_Parameters.Vector(value.Parameter); });
	}
	PackedParticleInput Pack(const ParticleColor& value) override
	{
		return Pack(
			value, [](vec4 color) { return color; }, vec4(1), true,
			[&] { return m_Parameters.Color(value.Parameter); });
	}

private:
	template <class Value, class T, class Widen, class Ask>
	PackedParticleInput Pack(const Value& value, Widen widen, T without, bool isOneChance, Ask ask)
	{
		PackedParticleInput out;
		out.A = widen(value.Value);
		out.B = widen(value.Most);
		out.How = {static_cast<uint32_t>(value.Kind), 0, isOneChance ? 1 : 0, 0};
		if (value.Kind == ParticleValueKind::Parameter)
		{
			out.A = widen(ask());
			out.How.x = static_cast<uint32_t>(ParticleValueKind::Constant);
		}
		else if (value.Kind == ParticleValueKind::Curve)
		{
			out.A = vec4(1); // The curve is multiplied with it.
			out.How.y = static_cast<uint32_t>(m_Into.Curves.size());
			for (uint32_t i = 0; i < PackedParticles::s_CurveSteps; i++)
				m_Into.Curves.push_back(widen(Along(value.Keys,
					static_cast<float>(i) / static_cast<float>(PackedParticles::s_CurveSteps - 1), without)));
		}
		return out;
	}

	const ParticleParameters& m_Parameters;
	PackedParticles& m_Into;
};

const ParticleModule* LastLife(const ParticleEmitter& emitter)
{
	const ParticleModule* last = nullptr;
	for (const ParticleModule& module : emitter.Start)
		if (module.IsOn && module.Kind == ParticleModuleKind::Life)
			last = &module;
	return last;
}

float LongestLife(const ParticleEmitter& emitter, const ParticleParameters& parameters)
{
	LifeModule life;
	if (const ParticleModule* module = LastLife(emitter))
		(void)FromJson(TypeOf<LifeModule>(), &life, module->Values, "Values"); // It was checked when it was read.
	return std::clamp(LargestOf(life.Seconds, parameters), 0.0f, s_LongestParticleLife);
}

} // namespace

float CurveAt(const std::vector<ParticleNumberKey>& keys, float at)
{
	return Along(keys, at, 1.0f);
}

float LargestOf(const ParticleNumber& value, const ParticleParameters& parameters)
{
	switch (value.Kind)
	{
	case ParticleValueKind::Constant:
		return value.Value;
	case ParticleValueKind::Random:
		return std::max(value.Value, value.Most);
	case ParticleValueKind::Curve:
		return value.Keys.empty() ? 1.0f : std::ranges::max_element(value.Keys, {}, &ParticleNumberKey::Value)->Value;
	case ParticleValueKind::Parameter:
		return parameters.Number(value.Parameter);
	}
	return 0;
}

// --- when they are made ---

EmitterSchedule::EmitterSchedule(const ParticleEmitter& emitter, const ParticleParameters& parameters, float chance)
	: m_Delay(static_cast<double>(emitter.Delay)),
	  m_Duration(static_cast<double>(emitter.Duration)),
	  m_Loops(emitter.Loops)
{
	if (!emitter.IsOn)
		return;
	const auto rate = [](float value) { return std::clamp(static_cast<double>(value), 0.0, 1e7); };
	const ParticleNumber& wanted = emitter.Rate;
	if (wanted.Kind == ParticleValueKind::Curve && !wanted.Keys.empty())
	{
		m_Pieces.push_back({0, rate(wanted.Keys.front().Value), 0});
		for (const ParticleNumberKey& key : wanted.Keys)
			m_Pieces.push_back({static_cast<double>(key.At) * m_Duration, rate(key.Value), 0});
		m_Pieces.push_back({m_Duration, rate(wanted.Keys.back().Value), 0});
		for (size_t i = 1; i < m_Pieces.size(); i++)
			m_Pieces[i].Before = m_Pieces[i - 1].Before + (m_Pieces[i].Rate + m_Pieces[i - 1].Rate) * 0.5 *
															  (m_Pieces[i].At - m_Pieces[i - 1].At);
	}
	else
	{
		const double level =
			rate(wanted.Kind == ParticleValueKind::Random ? wanted.Value + (wanted.Most - wanted.Value) * chance
														  : LargestOf(wanted, parameters));
		m_Pieces = {{0, level, 0}, {m_Duration, level, level * m_Duration}};
	}
	for (const Piece& piece : m_Pieces)
		m_MostPerSecond = std::max(m_MostPerSecond, piece.Rate);
	m_PerRound = m_Pieces.back().Before;
	for (const ParticleBurst& burst : emitter.Bursts)
		if (burst.Count > 0)
			m_Bursts.push_back(burst);
	m_InBursts = FromBursts(m_Duration);
}

double EmitterSchedule::FromRate(double within) const
{
	for (size_t i = 1; i < m_Pieces.size(); i++)
	{
		const Piece &from = m_Pieces[i - 1], &to = m_Pieces[i];
		if (within >= to.At && i + 1 < m_Pieces.size())
			continue;
		const double length = to.At - from.At, part = std::clamp(within - from.At, 0.0, length);
		const double rate = length > 0 ? from.Rate + (to.Rate - from.Rate) * part / length : from.Rate;
		return from.Before + (from.Rate + rate) * 0.5 * part;
	}
	return 0;
}

uint64_t EmitterSchedule::FromBursts(double within) const
{
	uint64_t made = 0;
	for (const ParticleBurst& burst : m_Bursts)
	{
		const double since = within - static_cast<double>(burst.At);
		if (since <= 0)
			continue;
		const double every = static_cast<double>(burst.Every);
		const double times = every > 0 ? std::min(std::ceil(since / every), static_cast<double>(burst.Times))
									   : static_cast<double>(burst.Times);
		made += static_cast<uint64_t>(times) * static_cast<uint64_t>(burst.Count);
	}
	return made;
}

uint64_t EmitterSchedule::MadeUntil(double seconds) const
{
	double within = seconds - m_Delay;
	if (!MakesAny() || !(within > 0))
		return 0;
	double rounds = 0;
	if (m_Loops)
	{
		rounds = std::floor(within / m_Duration);
		within -= rounds * m_Duration;
	}
	else
		within = std::min(within, m_Duration);
	// A little more, or a rate of 60 would miss one now and then.
	return static_cast<uint64_t>(rounds * m_PerRound + FromRate(within) + 1e-6) +
		   static_cast<uint64_t>(rounds) * m_InBursts + FromBursts(within);
}

float EmitterSchedule::PhaseAt(double seconds) const
{
	const double within = std::max(seconds - m_Delay, 0.0) / m_Duration;
	return static_cast<float>(m_Loops ? within - std::floor(within) : std::min(within, 1.0));
}

uint64_t EmitterSchedule::MostWithin(double life) const
{
	if (!MakesAny())
		return 0;
	const double rate = std::ceil(m_MostPerSecond * (life + s_ParticleTick)) + 1;
	const double rounds = m_Loops ? std::floor(life / m_Duration) + 1 : 1;
	const double most = rate + rounds * static_cast<double>(m_InBursts);
	return static_cast<uint64_t>(
		m_Loops ? most : std::min(most, std::ceil(m_PerRound) + static_cast<double>(m_InBursts)));
}

ParticleSpan SpanOf(const ParticleEffect& effect, const std::vector<ParticleParameterValue>& own)
{
	ParticleSpan span;
	const ParticleParameters parameters(effect, own);
	const auto makes = [&](const ParticleEmitter& emitter)
	{
		if (!emitter.IsOn)
			return false;
		// It may still get another rate while it plays.
		const bool canChange = emitter.Rate.Kind == ParticleValueKind::Parameter;
		return canChange || emitter.RatePerMetre > 0 || EmitterSchedule(emitter, parameters, 1).MakesAny();
	};
	for (const ParticleEmitter& emitter : effect.Emitters)
		if (emitter.Loops && makes(emitter))
			return {std::numeric_limits<double>::infinity(), 0};
	for (const ParticleEmitter& emitter : effect.Emitters)
		if (makes(emitter))
		{
			span.Emission =
				std::max(span.Emission, static_cast<double>(emitter.Delay) + static_cast<double>(emitter.Duration));
			span.Life = std::max(span.Life, static_cast<double>(LongestLife(emitter, parameters)));
		}
	return span;
}

// --- for the card ---

PackedParticleEmitter PackEmitter(
	const ParticleEmitter& emitter, const ParticleParameters& parameters, PackedParticles& into)
{
	PackedParticleEmitter out;
	out.FirstModule = static_cast<uint32_t>(into.Modules.size());
	out.LongestLife = LongestLife(emitter, parameters);
	InputPacker inputs(parameters, into);
	uint32_t number = 0;
	for (const auto* list : {&emitter.Start, &emitter.Update})
		for (const ParticleModule& module : *list)
		{
			number++; // Also for one that is off, so that the others keep their chances.
			if (!module.IsOn)
				continue;
			const ParticleModuleInfo& info = InfoOf(module.Kind);
			AnyValue values(*info.Values);
			(void)FromJson(values.GetType(), values.Data(), module.Values, "Values"); // As above.
			PackedParticleModule packed;
			packed.Head = {static_cast<uint32_t>(module.Kind), number * 4, 0, 0};
			info.Pack(values.Data(), packed, inputs);
			into.Modules.push_back(packed);
			(list == &emitter.Start ? out.StartCount : out.UpdateCount)++;
			if (module.Kind == ParticleModuleKind::Collide)
				out.Collides |= static_cast<const CollideModule*>(values.Data())->With == ParticleObstacle::Scene;
		}
	return out;
}

// --- where they are kept ---

std::optional<uint32_t> RangeAllocator::Take(uint32_t count)
{
	// The smallest that is large enough, so that large ones stay whole.
	auto best = m_Free.end();
	for (auto range = m_Free.begin(); range != m_Free.end(); ++range)
		if (range->Count >= count && (best == m_Free.end() || range->Count < best->Count))
			best = range;
	if (best == m_Free.end())
		return std::nullopt;
	const uint32_t first = best->First;
	best->First += count;
	best->Count -= count;
	if (best->Count == 0)
		m_Free.erase(best);
	return first;
}

void RangeAllocator::Free(uint32_t first, uint32_t count)
{
	if (count == 0)
		return;
	auto next = std::ranges::upper_bound(m_Free, first, {}, &Range::First);
	assert(next == m_Free.end() || first + count <= next->First);
	if (next != m_Free.end() && first + count == next->First)
	{
		next->First = first;
		next->Count += count;
	}
	else
		next = m_Free.insert(next, {first, count});
	if (next == m_Free.begin())
		return;
	const auto last = next - 1;
	assert(last->First + last->Count <= next->First);
	if (last->First + last->Count == next->First)
	{
		last->Count += next->Count;
		m_Free.erase(next);
	}
}

void RangeAllocator::Grow(uint32_t size)
{
	assert(size >= m_Size);
	const uint32_t first = std::exchange(m_Size, size);
	Free(first, size - first);
}

uint32_t RangeAllocator::Used() const
{
	uint32_t used = m_Size;
	for (const Range& range : m_Free)
		used -= range.Count;
	return used;
}

} // namespace Engine
