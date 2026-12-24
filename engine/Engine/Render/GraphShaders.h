#pragma once
// Shaders made of nodes on the graphics card, with what is set in their nodes. While a changed one is being compiled,
// or cannot be, things go on being drawn with the last one that could.
#include "Engine/Render/Passes.h"
#include "Engine/ShaderGraph/CompiledShader.h"

#include <unordered_map>
#include <utility>

namespace Engine
{

struct GraphOnCard
{
	uint32_t Number = 0;     // From 1, and never used again: pipelines are kept by it.
	uint32_t FirstValue = 0; // In the buffer.
	bool HasMotion = false;  // It changes with the clock.
	std::array<nvrhi::ShaderHandle, static_cast<size_t>(ShaderStage::Count)> Stages;
};

class GraphShaders
{
public:
	GraphShaders(nvrhi::IDevice* device, AssetDatabase& assets)
		: m_Device(device),
		  m_Assets(assets),
		  m_Kept(assets),
		  m_Compiled(&m_Kept)
	{
	}
	// Instead of only what is kept in the project. It has to be there for as long as this.
	void TakeFrom(CompiledShaders& compiled) { m_Compiled = &compiled; }

	bool HasNews() const { return m_Revision != m_Compiled->Revision(); }
	void Begin(); // Everything has to be asked for again.

	struct Answer
	{
		const GraphOnCard* Shader = nullptr; // Null: there is none to draw with,
		std::string Problem;                 // and this is why. Empty: it will be there soon.
		bool HasFailedImage = false;
	};
	using PlaceOf = std::function<uint32_t(AssetId image, TextureUse use, bool& hasFailed)>;
	Answer Get(AssetId id, const PlaceOf& placeOf);

	// The numbers of those that are drawn no more.
	std::vector<uint32_t> TakeDropped() { return std::exchange(m_Dropped, {}); }
	void Write(nvrhi::ICommandList* commands);
	nvrhi::IBuffer* Values() const { return m_Values.Get(); }

private:
	struct Known
	{
		GraphOnCard OnCard;
		uint64_t Key = 0;
		std::shared_ptr<const ShaderGraph> Graph; // What is drawn, which may be older than what is in the file.
		WrittenShader Written;

		uint32_t Version = 0; // Of the asset,
		std::shared_ptr<const ShaderGraph> Newest;
		WrittenShader NewestWritten;
		Answer Last;
		uint64_t Round = 0; // For which that is.
	};
	Answer Renew(AssetId id, Known& known, const PlaceOf& placeOf);

	nvrhi::IDevice* m_Device;
	AssetDatabase& m_Assets;
	KeptShaders m_Kept;
	CompiledShaders* m_Compiled;
	uint64_t m_Revision = 0;
	uint64_t m_Round = 1;
	uint32_t m_Count = 0;
	std::unordered_map<AssetId, Known> m_Known;
	std::vector<uint32_t> m_Dropped;
	std::vector<glm::uvec4> m_ValueData;
	GrowingBuffer m_Values{"ShaderValues", sizeof(glm::uvec4)};
	bool m_ValuesChanged = false;
};

} // namespace Engine
