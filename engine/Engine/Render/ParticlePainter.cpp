#include "Engine/Render/ParticlePainter.h"

#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Core/Hash.h"
#include "Engine/Core/Log.h"

#include <algorithm>
#include <bit>
#include <cmath>

#include "Shaders/ParticleMeshMeshMain.h"
#include "Shaders/ParticleMotionMotionMain.h"
#include "Shaders/ParticleMoveMoveMain.h"
#include "Shaders/ParticleParticlePixel.h"
#include "Shaders/ParticleParticleVertex.h"
#include "Shaders/ParticleSortAddUpMain.h"
#include "Shaders/ParticleSortCountMain.h"
#include "Shaders/ParticleSortKeysMain.h"
#include "Shaders/ParticleSortScatterMain.h"
#include "Shaders/ParticleSortSpreadMain.h"
#include "Shaders/ParticleSortTotalsMain.h"

namespace Engine
{

using nvrhi::BindingSetItem;

static_assert(sizeof(Shaders::Particle) == 80 && sizeof(Shaders::ParticleModuleData) == sizeof(PackedParticleModule) &&
			  sizeof(PackedParticleModule) == 192 && sizeof(Shaders::ParticleEmitterData) == 288);
static_assert(Shaders::ParticleCurveSteps == PackedParticles::s_CurveSteps);

static constexpr int64_t s_TicksAtOnce = 64;      // That one group of the shader goes through.
static constexpr int64_t s_MostToCatchUp = 1800;  // Half a minute: what is longer ago would not end in time.
static constexpr uint32_t s_MostInPool = 1 << 22; // 320 megabytes.
static constexpr uint32_t s_MostSorted = 1 << 20;
static constexpr uint64_t s_PicturesKept = 120; // In which it was not drawn. Then an emitter gives its room away.
static constexpr double s_LikelySpeed = 10;     // Metres a second, for particles that are made by the metre.
static constexpr float s_LikelyReach = 20;      // Metres, where an effect does not say.

Result<void> ParticlePainter::Create(nvrhi::IDevice* device)
{
	m_Device = device;
	for (const Result<void>& created : {
			 m_Motion.Create(device, {"MotionMain", s_ParticleMotionMotionMain}),
			 m_Move.Create(device, {"MoveMain", s_ParticleMoveMoveMain}),
			 m_Mesh.Create(device, {"MeshMain", s_ParticleMeshMeshMain}),
			 m_Keys.Create(device, {"KeysMain", s_ParticleSortKeysMain}),
			 m_Count.Create(device, {"CountMain", s_ParticleSortCountMain}),
			 m_AddUp.Create(device, {"AddUpMain", s_ParticleSortAddUpMain}),
			 m_Totals.Create(device, {"TotalsMain", s_ParticleSortTotalsMain}),
			 m_Spread.Create(device, {"SpreadMain", s_ParticleSortSpreadMain}),
			 m_Scatter.Create(device, {"ScatterMain", s_ParticleSortScatterMain}),
		 })
		if (!created)
			return created;
	m_Vertex = MakeShader(device, nvrhi::ShaderType::Vertex, {"ParticleVertex", s_ParticleParticleVertex});
	m_Pixel = MakeShader(device, nvrhi::ShaderType::Pixel, {"ParticlePixel", s_ParticleParticlePixel});
	m_Layout = device->createBindingLayout(nvrhi::BindingLayoutDesc()
			.setVisibility(nvrhi::ShaderType::AllGraphics)
			.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(22))
			.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(25))
			.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(26))
			.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(27))
			.addItem(nvrhi::BindingLayoutItem::Texture_SRV(28)));
	if (!m_Vertex || !m_Pixel || !m_Layout)
		return Error{"the shaders for particles were refused"};
	return {};
}

// --- what there is ---

void ParticlePainter::Gather(
	const RenderScene& scene, RenderAssets& assets, const RenderCamera& eye, float aspect, bool haveChanged)
{
	m_Picture++;
	m_Data.clear();
	m_Modules.clear();
	m_Curves.clear();
	m_Ticks.clear();
	m_Rounds.clear();
	m_Moves.clear();
	m_SortedEmitters.clear();
	m_Counts.clear();
	m_Flats.clear();
	m_Bodies.clear();
	m_SortCount = m_BodyCount = m_ParticleCount = 0;
	m_Farthest = 0;
	m_IsSoft = false;
	if (haveChanged)
		m_Missing.clear();
	m_Eye = eye.Position;
	m_Forward = eye.Rotation * vec3(0, 0, -1);
	m_Sees = SidesOf(ProjectionMatrix(eye.Lens, aspect, eye.Lens.Near + 1) * ViewMatrix(eye));
	m_Sees.Add(vec4(m_Forward, -glm::dot(m_Forward, m_Eye)));
	for (const RenderParticles& source : scene.Particles)
	{
		const Result<std::shared_ptr<const ParticleEffect>> effect =
			m_Assets.Load<ParticleEffect>(source.Component->Effect);
		if (!effect)
		{
			if (m_Missing.insert(source.Component->Effect).second && !assets.IsQuiet)
				Log::Warning("Render", "An effect of particles cannot be shown: {}", effect.GetError().Describe());
			continue;
		}
		// One that no game has begun yet: a scene that is being edited.
		const bool isStill = source.Component->Seconds < 0 && !source.Shown;
		if (isStill && !source.Component->IsPlaying)
			continue;
		const double seconds = source.Shown ? *source.Shown
							   : isStill    ? static_cast<double>((*effect)->ShownAt + source.Component->Start)
											: source.Component->Seconds;
		for (uint32_t i = 0; i < (*effect)->Emitters.size(); i++)
			Add(source, *effect, i, seconds, isStill, assets);
	}
	DropUnused();
}

void ParticlePainter::DropUnused()
{
	std::erase_if(m_States,
		[&](const auto& entry)
		{
			const State& state = entry.second;
			if (state.LastUse + s_PicturesKept >= m_Picture)
				return false;
			m_Room.Free(state.First, state.Capacity);
			return true;
		});
}

static void SetRows(vec4 (&rows)[3], const mat4& matrix)
{
	const mat4 turned = glm::transpose(matrix);
	for (int i = 0; i < 3; i++)
		rows[i] = turned[i];
}

void ParticlePainter::Add(const RenderParticles& source, const std::shared_ptr<const ParticleEffect>& effect,
	uint32_t index, double seconds, bool isStill, RenderAssets& assets)
{
	const ParticleEmitter& emitter = effect->Emitters[index];
	const float volume = std::abs(glm::determinant(mat3(source.WorldFromLocal)));
	if (!emitter.IsOn || !std::isfinite(volume) || volume < 1e-12f)
		return;
	const vec3 center(source.WorldFromLocal[3]);
	const float scale = std::cbrt(volume);
	const float reach = effect->Reach > 0 ? effect->Reach * scale : 0;
	const Bounds box = reach > 0 ? Bounds{center - reach, center + reach} : Bounds{vec3(-1e6f), vec3(1e6f)};
	const bool isBody = emitter.Look.Kind == ParticleDrawKind::Mesh;
	// What cannot be seen is not moved either: it catches up when it can be. A body may still throw its shadow here.
	if (reach > 0 && !isBody && !m_Sees.Touches(box))
		return;

	State& state = m_States[{source.World, source.Id, index}];
	const uint32_t seed = static_cast<uint32_t>(HashText(std::to_string(index), source.Seed));
	const ParticleParameters parameters(*effect, source.Component->Parameters);
	const bool isNew = state.Effect != effect || state.Seed != seed || state.Capacity == 0;
	const bool hasOtherValues = isNew || state.Parameters != source.Component->Parameters;
	if (hasOtherValues)
	{
		state.Effect = effect;
		state.Parameters = source.Component->Parameters;
		state.Seed = seed;
		state.Packed = {};
		state.Program = PackEmitter(emitter, parameters, state.Packed);
		state.LongestLife = isNew ? state.Program.LongestLife : std::max(state.LongestLife, state.Program.LongestLife);
	}
	const EmitterSchedule schedule(emitter, parameters, static_cast<float>(seed >> 8) / 16777216.0f);
	const double life = static_cast<double>(state.LongestLife);
	const auto lifeTicks = static_cast<int64_t>(std::ceil(life / s_ParticleTick)) + 1;
	// A little more, because sums of steps are never quite what they should be.
	const auto tick = static_cast<int64_t>(std::floor(std::max(seconds, 0.0) / s_ParticleTick + 1e-4));
	const bool isMoved = isStill && state.Place != source.WorldFromLocal;
	const bool beginsAnew = isNew || state.Round != source.Component->Round || tick < state.Tick ||
							tick - state.Tick > std::min(lifeTicks, s_MostToCatchUp) || isMoved ||
							(isStill && hasOtherValues);

	const double most = static_cast<double>(schedule.MostWithin(life + s_ParticleTick)) +
						static_cast<double>(emitter.RatePerMetre) * s_LikelySpeed * life;
	const uint32_t wanted =
		emitter.MostParticles > 0
			? static_cast<uint32_t>(emitter.MostParticles)
			: (static_cast<uint32_t>(std::clamp(most, 1.0, double(ParticleEmitter::s_MostParticles))) + 63) / 64 * 64;
	state.LastUse = m_Picture;
	if (!MakeRoom(state, wanted, emitter.MostParticles > 0, !beginsAnew))
		return;
	if (beginsAnew)
	{
		state.Round = source.Component->Round;
		Begin(state, schedule, source, std::max({int64_t(0), tick - lifeTicks, tick - s_MostToCatchUp}));
	}

	Shaders::ParticleEmitterData data{};
	const mat4 same(1.0f);
	const bool isLocal = emitter.MovesAlong;
	SetRows(data.SourceBefore, isLocal ? same : state.Place);
	SetRows(data.SourceNow, isLocal ? same : source.WorldFromLocal);
	SetRows(data.World, isLocal ? source.WorldFromLocal : same);
	SetRows(data.FromWorld, isLocal ? glm::inverse(source.WorldFromLocal) : same);
	if (tick > state.Tick && !isLocal)
		data.SourceVelocity = (center - vec3(state.Place[3])) /
							  static_cast<float>(static_cast<double>(tick - state.Tick) * s_ParticleTick);
	data.SizeScale = scale;
	data.PoolFirst = state.First;
	data.Capacity = state.Capacity;
	data.FirstModule = static_cast<uint32_t>(m_Modules.size());
	data.StartCount = state.Program.StartCount;
	data.UpdateCount = state.Program.UpdateCount;
	data.Seed = seed;
	data.FirstCurve = static_cast<uint32_t>(m_Curves.size());
	data.Rest = static_cast<float>(std::max(seconds - static_cast<double>(tick) * s_ParticleTick, 0.0));
	Advance(state, schedule, emitter, source, tick);

	const auto alive = static_cast<size_t>(lifeTicks);
	const uint64_t gone = state.Made.size() > alive ? state.Made[state.Made.size() - 1 - alive] : state.Made.front();
	const uint64_t made = state.Made.back();
	const uint64_t oldest = std::max(gone, made > state.Capacity ? made - state.Capacity : 0);
	const auto count = static_cast<uint32_t>(made - oldest);
	data.FirstSlot = static_cast<uint32_t>(oldest % state.Capacity);
	const bool isAdvancing = !m_Rounds.empty() && m_Rounds.back().Push.Emitter == m_Data.size();
	if (count == 0 && !isAdvancing)
		return;
	AddLook(emitter, source, data, count, box, assets);
	m_Data.push_back(data);
	m_Counts.push_back(count);
	m_ParticleCount += count;
	m_Modules.insert(m_Modules.end(), state.Packed.Modules.begin(), state.Packed.Modules.end());
	m_Curves.insert(m_Curves.end(), state.Packed.Curves.begin(), state.Packed.Curves.end());
	m_Farthest = std::max(
		m_Farthest, glm::dot(center - m_Eye, m_Forward) + (reach > 0 ? reach : s_LikelyReach * std::max(scale, 1.0f)));
}

bool ParticlePainter::MakeRoom(State& state, uint32_t wanted, bool isExact, bool keeps)
{
	// What has too much of it keeps it: it may need it again.
	if (state.Capacity == wanted || (state.Capacity > wanted && !isExact && state.Capacity / 4 <= wanted))
		return true;
	if (state.Capacity > 0 && !keeps)
	{
		m_Room.Free(state.First, state.Capacity);
		state.Capacity = 0;
	}
	const uint32_t capacity =
		keeps && !isExact && wanted > state.Capacity
			? std::min(std::max(wanted, state.Capacity / 2 * 3), uint32_t(ParticleEmitter::s_MostParticles))
			: wanted;
	std::optional<uint32_t> first = m_Room.Take(capacity);
	if (!first)
	{
		const uint32_t size = std::max({m_Room.Size() * 2, m_Room.Size() + capacity, 1u << 14});
		if (m_Room.Size() + capacity <= s_MostInPool)
		{
			m_Room.Grow(std::min(size, s_MostInPool));
			first = m_Room.Take(capacity);
		}
	}
	if (!first)
	{
		if (!std::exchange(m_IsFull, true))
			Log::Warning("Render",
				"There are too many particles: {} have room at the same time. Some emitters are not shown",
				s_MostInPool);
		return state.Capacity > 0; // Then it goes on with what it has.
	}
	if (state.Capacity > 0)
	{
		const uint64_t made = state.Made.back();
		const uint32_t count =
			static_cast<uint32_t>(std::min<uint64_t>({made - state.Made.front(), state.Capacity, capacity}));
		if (count > 0)
			m_Moves.push_back({state.First, state.Capacity, static_cast<uint32_t>((made - count) % state.Capacity),
				*first, capacity, static_cast<uint32_t>((made - count) % capacity), count, 0});
		m_Room.Free(state.First, state.Capacity); // Who gets it next writes there only after it was read.
	}
	state.First = *first;
	state.Capacity = capacity;
	return true;
}

// A source begins and ends between two ticks. That has to be the same tick as the one up to which its particles were
// moved then, or a burst at its very beginning would be missed.
static double WholeTicks(double seconds)
{
	return std::floor(seconds / s_ParticleTick + 1e-4); // As in Add.
}

// Nothing of what was there before counts any more. Whoever sees it now for the first time has it as it would be if it
// had been seen from its beginning on.
void ParticlePainter::Begin(State& state, const EmitterSchedule& schedule, const RenderParticles& source, int64_t tick)
{
	state.LongestLife = state.Program.LongestLife;
	state.Tick = tick;
	const double since = std::min(static_cast<double>(tick), WholeTicks(source.Component->EndedAt));
	state.Made = {schedule.MadeUntil((since - WholeTicks(source.Component->BeganAt)) * s_ParticleTick)};
	state.Place = source.WorldFromLocal;
	state.Metres = 0;
}

void ParticlePainter::Advance(State& state, const EmitterSchedule& schedule, const ParticleEmitter& emitter,
	const RenderParticles& source, int64_t tick)
{
	const int64_t ticks = tick - state.Tick;
	if (ticks <= 0)
		return;
	const ParticleSource& component = *source.Component;
	const auto lifeTicks = static_cast<size_t>(std::ceil(static_cast<double>(state.LongestLife) / s_ParticleTick)) + 1;
	const double metres = static_cast<double>(emitter.RatePerMetre) *
						  static_cast<double>(glm::distance(vec3(state.Place[3]), vec3(source.WorldFromLocal[3]))) /
						  static_cast<double>(ticks);
	const double firstOfAll = static_cast<double>(emitter.Delay);
	const double lastOfAll =
		emitter.Loops ? std::numeric_limits<double>::infinity() : firstOfAll + static_cast<double>(emitter.Duration);
	const double began = WholeTicks(component.BeganAt);
	const double end = (WholeTicks(component.EndedAt) - began) * s_ParticleTick;
	const auto emitterIndex = static_cast<uint32_t>(m_Data.size());
	const float blendStep = 1.0f / static_cast<float>(ticks);
	for (int64_t begin = 0; begin < ticks; begin += s_TicksAtOnce)
	{
		const int64_t count = std::min(ticks - begin, s_TicksAtOnce);
		const uint64_t before = state.Made.back();
		const uint64_t gone =
			state.Made.size() > lifeTicks ? state.Made[state.Made.size() - 1 - lifeTicks] : state.Made.front();
		const auto firstTick = static_cast<uint32_t>(m_Ticks.size());
		for (int64_t i = 0; i < count; i++)
		{
			const double from = (static_cast<double>(state.Tick + begin + i) - began) * s_ParticleTick;
			const double to = (static_cast<double>(state.Tick + begin + i + 1) - began) * s_ParticleTick;
			uint64_t made = schedule.MadeUntil(std::min(to, end)) - schedule.MadeUntil(std::min(from, end));
			if (metres > 0 && to > firstOfAll && from < std::min(lastOfAll, end))
			{
				state.Metres += metres;
				const double whole = std::floor(state.Metres);
				state.Metres -= whole;
				made += static_cast<uint64_t>(std::min(whole, double(ParticleEmitter::s_MostParticles)));
			}
			state.Made.push_back(state.Made.back() + made);
			m_Ticks.push_back({0, schedule.PhaseAt(to)});
		}
		const uint64_t after = state.Made.back();
		const uint64_t oldest = std::max(gone, after > state.Capacity ? after - state.Capacity : 0);
		if (after == oldest)
		{
			m_Ticks.resize(firstTick);
			continue;
		}
		for (size_t i = 0; i < static_cast<size_t>(count); i++)
		{
			const uint64_t until = state.Made[state.Made.size() - static_cast<size_t>(count) + i];
			m_Ticks[firstTick + i].MadeUntil = static_cast<uint32_t>(until > oldest ? until - oldest : 0);
		}
		Shaders::ParticleMotionPush push{};
		push.Emitter = emitterIndex;
		push.FirstSlot = static_cast<uint32_t>(oldest % state.Capacity);
		push.Count = static_cast<uint32_t>(after - oldest);
		push.Loaded = static_cast<uint32_t>(before > oldest ? before - oldest : 0);
		push.FirstNumber = static_cast<uint32_t>(oldest);
		push.FirstTick = firstTick;
		push.Ticks = static_cast<uint32_t>(count);
		push.FirstBlend = static_cast<float>(begin) * blendStep;
		push.BlendStep = blendStep;
		push.Seconds = static_cast<float>(static_cast<double>(state.Tick + begin) * s_ParticleTick);
		push.TickLength = static_cast<float>(s_ParticleTick);
		m_Rounds.push_back({static_cast<uint32_t>(begin / s_TicksAtOnce), push});
	}
	while (state.Made.size() > lifeTicks + 1)
		state.Made.pop_front();
	state.Tick = tick;
	state.Place = source.WorldFromLocal;
}

void ParticlePainter::AddLook(const ParticleEmitter& emitter, const RenderParticles& source,
	Shaders::ParticleEmitterData& data, uint32_t count, const Bounds& box, RenderAssets& assets)
{
	const ParticleLook& look = emitter.Look;
	const auto index = static_cast<uint32_t>(m_Data.size());
	data.FrameCount = 1;
	if (look.Kind == ParticleDrawKind::Mesh)
	{
		data.Flags = look.LooksAhead ? Shaders::ParticleLooksAhead : 0;
		if (!look.Mesh || count == 0)
			return;
		const MeshOnCard& mesh = assets.GetMesh(look.Mesh);
		for (uint32_t part = 0; part < mesh.Parts.size(); part++)
		{
			if (mesh.Parts[part].IndexCount == 0)
				continue;
			const MaterialOnCard material =
				assets.GetMaterial(look.Material ? look.Material : mesh.Parts[part].Material);
			m_Bodies.push_back({index, count, m_BodyCount, &mesh, part, material,
				look.CastsShadows && material.Mode != MaterialMode::Transparent, box, source.Order});
			m_BodyCount += count;
		}
		return;
	}
	const SheetOnCard& sheet = assets.GetSheet(look.Texture);
	data.FirstFrame = sheet.FirstFrame;
	data.FrameCount = std::max(static_cast<uint32_t>(sheet.Frames.size()), 1u);
	data.Proportions = look.Proportions;
	data.Stretch = look.Stretch;
	data.SoftDistance = look.SoftDistance;
	data.Flags = (look.Texture ? 0 : Shaders::ParticleIsDot) | (look.IsLit ? Shaders::ParticleIsLit : 0) |
				 (look.Blend == ParticleBlend::Added ? Shaders::ParticleAddsLight : 0) |
				 (look.Facing == ParticleFacing::Velocity ? Shaders::ParticleFacesVelocity : 0) |
				 (look.Facing == ParticleFacing::Ground ? Shaders::ParticleLiesLevel : 0) |
				 (look.BlendsFrames ? Shaders::ParticleBlendsFrames : 0);
	if (count == 0)
		return;
	if (look.IsSorted && look.Blend == ParticleBlend::Mixed && count > 1 && m_SortCount + count <= s_MostSorted &&
		m_SortedEmitters.size() < 0x10000)
	{
		data.Flags |= Shaders::ParticleIsSorted;
		data.FirstSorted = m_SortCount;
		m_SortCount += count;
		m_SortedEmitters.push_back(index);
	}
	m_IsSoft |= look.SoftDistance > 0;
	m_Flats.push_back({index, count, vec3(source.WorldFromLocal[3]), source.Order, source.Component->Layer});
}

// --- on the card ---

bool ParticlePainter::GrowPool(nvrhi::ICommandList* commands)
{
	if (m_Pool && m_PoolSize >= m_Room.Size())
		return true;
	const uint32_t size = std::max(m_Room.Size(), 64u);
	nvrhi::BufferHandle pool = m_Device->createBuffer(nvrhi::BufferDesc()
			.setDebugName("Particles")
			.setByteSize(uint64_t(size) * sizeof(Shaders::Particle))
			.setStructStride(sizeof(Shaders::Particle))
			.setCanHaveUAVs(true)
			.enableAutomaticStateTracking(nvrhi::ResourceStates::ShaderResource));
	if (!pool)
		return false;
	if (m_Pool)
		commands->copyBuffer(pool, 0, m_Pool, 0, uint64_t(m_PoolSize) * sizeof(Shaders::Particle));
	m_Pool = pool;
	m_PoolSize = size;
	return true;
}

static uint32_t GroupsOf(uint32_t count, uint32_t size)
{
	return (count + size - 1) / size;
}

void ParticlePainter::Simulate(
	nvrhi::ICommandList* commands, nvrhi::IBuffer* frame, nvrhi::ITexture* depth, nvrhi::ITexture* normals)
{
	if (m_Data.empty())
		return;
	if (!GrowPool(commands))
	{
		Log::Error("Render", "The graphics card has no memory left for {} particles", m_Room.Size());
		// All begin anew with less.
		m_States.clear();
		m_Room = {};
		m_Pool = nullptr;
		m_PoolSize = 0;
		m_Data.clear();
		m_Rounds.clear();
		m_Moves.clear();
		m_SortedEmitters.clear();
		m_SortCount = 0;
		(void)GrowPool(commands);
	}
	m_EmitterBuffer.Write(m_Device, commands, m_Data.data(), m_Data.size());
	m_ModuleBuffer.Write(m_Device, commands, m_Modules.data(), m_Modules.size());
	m_CurveBuffer.Write(m_Device, commands, m_Curves.data(), m_Curves.size());
	m_TickBuffer.Write(m_Device, commands, m_Ticks.data(), m_Ticks.size());
	for (const Shaders::ParticleMovePush& move : m_Moves)
	{
		m_Move.Run(commands,
			m_MoveSet.Get(m_Move, nvrhi::BindingSetDesc()
									  .addItem(BindingSetItem::PushConstants(0, sizeof(move)))
									  .addItem(BindingSetItem::StructuredBuffer_UAV(0, m_Pool))),
			move, GroupsOf(move.Count, Shaders::ParticleGroup));
		WaitForPool(commands);
	}
	if (m_Rounds.empty())
		return;
	nvrhi::IBindingSet* set =
		m_MotionSet.Get(m_Motion, nvrhi::BindingSetDesc()
									  .addItem(BindingSetItem::ConstantBuffer(0, frame))
									  .addItem(BindingSetItem::PushConstants(1, sizeof(Shaders::ParticleMotionPush)))
									  .addItem(BindingSetItem::StructuredBuffer_SRV(0, m_EmitterBuffer.Get()))
									  .addItem(BindingSetItem::StructuredBuffer_SRV(1, m_ModuleBuffer.Get()))
									  .addItem(BindingSetItem::StructuredBuffer_SRV(2, m_CurveBuffer.Get()))
									  .addItem(BindingSetItem::StructuredBuffer_SRV(3, m_TickBuffer.Get()))
									  .addItem(BindingSetItem::Texture_SRV(4, depth))
									  .addItem(BindingSetItem::Texture_SRV(5, normals))
									  .addItem(BindingSetItem::StructuredBuffer_UAV(0, m_Pool)));
	// Emitters write where no other does, so only the rounds of one have to wait for each other.
	std::ranges::stable_sort(m_Rounds, {}, &RoundOfTicks::Turn);
	uint32_t turn = 0;
	for (const RoundOfTicks& round : m_Rounds)
	{
		if (round.Turn != std::exchange(turn, round.Turn))
			WaitForPool(commands);
		m_Motion.Run(commands, set, round.Push, GroupsOf(round.Push.Count, Shaders::ParticleGroup));
	}
}

// NVRHI only does it by itself when something else is bound.
void ParticlePainter::WaitForPool(nvrhi::ICommandList* commands)
{
	commands->setBufferState(m_Pool, nvrhi::ResourceStates::UnorderedAccess);
	commands->commitBarriers();
}

void ParticlePainter::Sort(nvrhi::ICommandList* commands, nvrhi::IBuffer* frame)
{
	if (m_Data.empty())
		return;
	const uint32_t blocks = GroupsOf(m_SortCount, Shaders::ParticleSortBlock);
	const uint32_t counts = blocks * Shaders::ParticleDigits, sums = GroupsOf(counts, Shaders::ParticleSortBlock);
	for (GrowingBuffer& keys : m_KeyBuffers)
		keys.Reserve(m_Device, m_SortCount);
	m_CountBuffer.Reserve(m_Device, counts);
	m_SumBuffer.Reserve(m_Device, sums);
	m_SortedKeys = 0;
	if (m_SortedEmitters.empty())
		return;

	const auto pushed = BindingSetItem::PushConstants(1, sizeof(Shaders::ParticleSortPush));
	nvrhi::IBuffer* first = m_KeyBuffers[0].Get();
	nvrhi::IBindingSet* keysSet =
		m_KeysSet.Get(m_Keys, nvrhi::BindingSetDesc()
								  .addItem(BindingSetItem::ConstantBuffer(0, frame))
								  .addItem(pushed)
								  .addItem(BindingSetItem::StructuredBuffer_SRV(0, m_EmitterBuffer.Get()))
								  .addItem(BindingSetItem::StructuredBuffer_SRV(1, m_Pool))
								  .addItem(BindingSetItem::StructuredBuffer_UAV(0, first)));
	commands->setEnableUavBarriersForBuffer(first, false);
	for (uint32_t place = 0; place < m_SortedEmitters.size(); place++)
	{
		const uint32_t emitter = m_SortedEmitters[place];
		const Shaders::ParticleSortPush push{emitter, m_Counts[emitter], 0, 0, place, 0, 0, 0};
		m_Keys.Run(commands, keysSet, push, GroupsOf(m_Counts[emitter], Shaders::ParticleGroup));
	}
	commands->setEnableUavBarriersForBuffer(first, true);

	const auto countsOut = BindingSetItem::StructuredBuffer_UAV(1, m_CountBuffer.Get());
	const auto sumsOut = BindingSetItem::StructuredBuffer_UAV(2, m_SumBuffer.Get());
	const auto bits = static_cast<uint32_t>(16 + std::bit_width(m_SortedEmitters.size() - 1));
	for (uint32_t shift = 0; shift < bits; shift += 4)
	{
		const size_t from = m_SortedKeys, to = 1 - from;
		const auto keysIn = BindingSetItem::StructuredBuffer_SRV(2, m_KeyBuffers[from].Get());
		Shaders::ParticleSortPush push{0, m_SortCount, shift, blocks, 0, 0, 0, 0};
		m_Count.Run(commands,
			m_CountSets[from].Get(m_Count, nvrhi::BindingSetDesc().addItem(pushed).addItem(keysIn).addItem(countsOut)),
			push, blocks);
		push.Count = counts;
		m_AddUp.Run(commands,
			m_AddUpSet.Get(m_AddUp, nvrhi::BindingSetDesc().addItem(pushed).addItem(countsOut).addItem(sumsOut)), push,
			sums);
		push.Count = sums;
		m_Totals.Run(
			commands, m_TotalsSet.Get(m_Totals, nvrhi::BindingSetDesc().addItem(pushed).addItem(sumsOut)), push, 1);
		push.Count = counts;
		m_Spread.Run(commands,
			m_SpreadSet.Get(m_Spread, nvrhi::BindingSetDesc().addItem(pushed).addItem(countsOut).addItem(sumsOut)),
			push, sums);
		push.Count = m_SortCount;
		m_Scatter.Run(commands,
			m_ScatterSets[from].Get(
				m_Scatter, nvrhi::BindingSetDesc()
							   .addItem(pushed)
							   .addItem(keysIn)
							   .addItem(BindingSetItem::StructuredBuffer_UAV(0, m_KeyBuffers[to].Get()))
							   .addItem(countsOut)),
			push, blocks);
		m_SortedKeys = to;
	}
}

void ParticlePainter::PlaceBodies(nvrhi::ICommandList* commands, nvrhi::IBuffer* instances, uint32_t first)
{
	if (m_Bodies.empty() || m_Data.empty())
		return;
	nvrhi::IBindingSet* set =
		m_MeshSet.Get(m_Mesh, nvrhi::BindingSetDesc()
								  .addItem(BindingSetItem::PushConstants(0, sizeof(Shaders::ParticleMeshPush)))
								  .addItem(BindingSetItem::StructuredBuffer_SRV(0, m_EmitterBuffer.Get()))
								  .addItem(BindingSetItem::StructuredBuffer_SRV(1, m_Pool))
								  .addItem(BindingSetItem::StructuredBuffer_UAV(0, instances)));
	commands->setEnableUavBarriersForBuffer(instances, false);
	for (const Body& body : m_Bodies)
	{
		const Shaders::ParticleMeshPush push{body.Emitter, body.Count, first + body.First, body.Material.Index,
			body.Material.Shader ? body.Material.Shader->FirstValue : 0, 0, 0, 0};
		m_Mesh.Run(commands, set, push, GroupsOf(body.Count, Shaders::ParticleGroup));
	}
	commands->setEnableUavBarriersForBuffer(instances, true);
}

nvrhi::IBindingSet* ParticlePainter::Resources(const RenderAssets& assets, nvrhi::ITexture* distances)
{
	return m_DrawSet.Get(m_Device, m_Layout,
		nvrhi::BindingSetDesc()
			.addItem(BindingSetItem::StructuredBuffer_SRV(22, assets.Frames()))
			.addItem(BindingSetItem::StructuredBuffer_SRV(25, m_EmitterBuffer.Get()))
			.addItem(BindingSetItem::StructuredBuffer_SRV(26, m_Pool))
			.addItem(BindingSetItem::StructuredBuffer_SRV(27, m_KeyBuffers[m_SortedKeys].Get()))
			.addItem(BindingSetItem::Texture_SRV(28, distances)));
}

} // namespace Engine
