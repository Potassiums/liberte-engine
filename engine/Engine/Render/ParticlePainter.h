#pragma once
// Particles for the renderer: finds out which emitters have made how many since the last picture, has the card move
// them, and brings them into order. docs/PARTICLES.md tells how all of it works together.
#include "Engine/Particles/ParticleProgram.h"
#include "Engine/Render/RenderAssets.h"
#include "Engine/Render/RenderScene.h"
#include "Engine/Render/Shaders/ParticleTypes.hlsli"

#include <deque>
#include <map>
#include <set>
#include <span>
#include <tuple>

namespace Engine
{

class ParticlePainter
{
public:
	struct Flat // An emitter whose particles are pictures.
	{
		uint32_t Emitter = 0; // Its number on the card.
		uint32_t Count = 0;   // Of its particles, or a few more: some may be gone already.
		vec3 Center{0.0f};
		uint32_t Order = 0; // As in RenderScene.
		int Layer = 0;
	};
	struct Body // One part of a mesh that is drawn for each particle of an emitter.
	{
		uint32_t Emitter = 0;
		uint32_t Count = 0;
		uint32_t First = 0; // Among the instances of all bodies.
		const MeshOnCard* Mesh = nullptr;
		uint32_t Part = 0;
		MaterialOnCard Material;
		bool CastsShadows = false;
		Bounds Box; // In which they are.
		uint32_t Order = 0;
	};

	explicit ParticlePainter(AssetDatabase& assets)
		: m_Assets(assets)
	{
	}
	Result<void> Create(nvrhi::IDevice* device);

	// `haveChanged`: assets were loaded anew.
	void Gather(
		const RenderScene& scene, RenderAssets& assets, const RenderCamera& eye, float aspect, bool haveChanged);
	const std::vector<Flat>& Flats() const { return m_Flats; }
	const std::vector<Body>& Bodies() const { return m_Bodies; }
	uint32_t BodyCount() const { return m_BodyCount; } // Of all instances.
	uint32_t Particles() const { return m_ParticleCount; }
	uint32_t Emitters() const { return static_cast<uint32_t>(m_Data.size()); }
	float Farthest() const { return m_Farthest; } // As FlatPainter's.
	bool IsSoft() const { return m_IsSoft; }      // Some need to know how far away what is solid is.
	bool HasMoved() const { return !m_Rounds.empty(); }

	// `depth` and `normals` are those of what is solid in this picture.
	void Simulate(
		nvrhi::ICommandList* commands, nvrhi::IBuffer* frame, nvrhi::ITexture* depth, nvrhi::ITexture* normals);
	void Sort(nvrhi::ICommandList* commands, nvrhi::IBuffer* frame);
	// Writes Shaders::Instance for all bodies, from this one on.
	void PlaceBodies(nvrhi::ICommandList* commands, nvrhi::IBuffer* instances, uint32_t first);

	nvrhi::IShader* VertexShader() const { return m_Vertex; }
	nvrhi::IShader* PixelShader() const { return m_Pixel; }
	nvrhi::IBindingLayout* Layout() const { return m_Layout; }
	nvrhi::IBindingSet* Resources(const RenderAssets& assets, nvrhi::ITexture* distances);

private:
	struct State // Of one emitter of one source, for as long as it is drawn now and then.
	{
		std::shared_ptr<const ParticleEffect> Effect;
		std::vector<ParticleParameterValue> Parameters;
		PackedParticles Packed;
		PackedParticleEmitter Program;
		uint32_t Seed = 0;
		uint32_t Round = 0;               // As ParticleSource.
		uint32_t First = 0, Capacity = 0; // In the pool. No capacity: it has no place there.
		int64_t Tick = 0;                 // Of the source's time, up to which its particles were moved.
		std::deque<uint64_t> Made;        // How many there had been after each of the last ticks, up to this one.
		float LongestLife = 0;
		mat4 Place{1.0f};  // Where the source was then.
		double Metres = 0; // Not yet enough for another particle.
		uint64_t LastUse = 0;
	};
	using StateKey = std::tuple<uint64_t, EntityId, uint32_t>; // The world, the entity, and which of the emitters.

	void Add(const RenderParticles& source, const std::shared_ptr<const ParticleEffect>& effect, uint32_t index,
		double seconds, bool isStill, RenderAssets& assets);
	// `isExact`: it may have no more than that. `keeps`: its particles go on.
	bool MakeRoom(State& state, uint32_t wanted, bool isExact, bool keeps);
	void Begin(State& state, const EmitterSchedule& schedule, const RenderParticles& source, int64_t tick);
	void Advance(State& state, const EmitterSchedule& schedule, const ParticleEmitter& emitter,
		const RenderParticles& source, int64_t tick);
	void AddLook(const ParticleEmitter& emitter, const RenderParticles& source, Shaders::ParticleEmitterData& data,
		uint32_t count, const Bounds& box, RenderAssets& assets);
	void DropUnused();
	bool GrowPool(nvrhi::ICommandList* commands);
	void WaitForPool(nvrhi::ICommandList* commands); // What was written there is read next.

	AssetDatabase& m_Assets;
	nvrhi::IDevice* m_Device = nullptr;
	ComputePass m_Motion, m_Move, m_Mesh, m_Keys, m_Count, m_AddUp, m_Totals, m_Spread, m_Scatter;
	nvrhi::ShaderHandle m_Vertex, m_Pixel;
	nvrhi::BindingLayoutHandle m_Layout;

	nvrhi::BufferHandle m_Pool;
	uint32_t m_PoolSize = 0;
	RangeAllocator m_Room;
	GrowingBuffer m_EmitterBuffer{"ParticleEmitters", sizeof(Shaders::ParticleEmitterData)};
	GrowingBuffer m_ModuleBuffer{"ParticleModules", sizeof(PackedParticleModule)};
	GrowingBuffer m_CurveBuffer{"ParticleCurves", sizeof(vec4)};
	GrowingBuffer m_TickBuffer{"ParticleTicks", sizeof(Shaders::ParticleTick)};
	std::array<GrowingBuffer, 2> m_KeyBuffers{
		GrowingBuffer{"ParticleKeys", sizeof(uvec2), true}, GrowingBuffer{"SortedParticleKeys", sizeof(uvec2), true}};
	GrowingBuffer m_CountBuffer{"ParticleDigits", sizeof(uint32_t), true};
	GrowingBuffer m_SumBuffer{"ParticleDigitSums", sizeof(uint32_t), true};
	size_t m_SortedKeys = 0; // Which of the two they are in at last.
	CachedBindings m_MotionSet, m_MoveSet, m_MeshSet, m_KeysSet, m_AddUpSet, m_TotalsSet, m_SpreadSet, m_DrawSet;
	std::array<CachedBindings, 2> m_CountSets, m_ScatterSets;

	std::map<StateKey, State> m_States;
	std::set<AssetId> m_Missing; // Effects that cannot be read, about which that was said.
	uint64_t m_Picture = 0;
	bool m_IsFull = false; // That was said.

	// Of this picture.
	std::vector<Shaders::ParticleEmitterData> m_Data;
	std::vector<PackedParticleModule> m_Modules;
	std::vector<vec4> m_Curves;
	std::vector<Shaders::ParticleTick> m_Ticks;
	struct RoundOfTicks // Rounds of one emitter wait for each other, those of different ones do not.
	{
		uint32_t Turn = 0;
		Shaders::ParticleMotionPush Push;
	};
	std::vector<RoundOfTicks> m_Rounds;
	std::vector<Shaders::ParticleMovePush> m_Moves;
	std::vector<uint32_t> m_SortedEmitters; // In the order of their keys.
	std::vector<uint32_t> m_Counts;         // Of the particles of each emitter.
	uint32_t m_SortCount = 0;
	std::vector<Flat> m_Flats;
	std::vector<Body> m_Bodies;
	uint32_t m_BodyCount = 0;
	uint32_t m_ParticleCount = 0;
	Frustum m_Sees;
	vec3 m_Eye{0.0f}, m_Forward{0.0f};
	float m_Farthest = 0;
	bool m_IsSoft = false;
};

} // namespace Engine
