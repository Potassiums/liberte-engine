#include "Engine/Render/GraphShaders.h"

#include <algorithm>
#include <iterator>

namespace Engine
{

void GraphShaders::Begin()
{
	m_Revision = m_Compiled->Revision();
	m_Round++;
	m_ValueData.assign(1, glm::uvec4(0)); // An empty buffer cannot be bound.
	m_ValuesChanged = true;
	std::erase_if(m_Known,
		[&](const auto& known)
		{
			if (m_Assets.Find(known.first))
				return false;
			if (known.second.OnCard.Number)
				m_Dropped.push_back(known.second.OnCard.Number);
			return true;
		});
}

GraphShaders::Answer GraphShaders::Get(AssetId id, const PlaceOf& placeOf)
{
	Known& known = m_Known[id];
	if (known.Round != m_Round)
	{
		known.Round = m_Round;
		known.Last = Renew(id, known, placeOf);
	}
	return known.Last;
}

GraphShaders::Answer GraphShaders::Renew(AssetId id, Known& known, const PlaceOf& placeOf)
{
	const AssetEntry* entry = m_Assets.Find(id);
	if (!known.Newest || !entry || known.Version != entry->Version)
	{
		Result<std::shared_ptr<const ShaderGraph>> graph = m_Assets.Load<ShaderGraph>(id);
		if (!graph)
			return {nullptr, graph.GetError().Describe()};
		known.Version = entry->Version;
		known.Newest = graph.Take();
		known.NewestWritten = WriteShader(*known.Newest);
	}
	const CompiledShaders::Answer found = m_Compiled->Find(id, known.NewestWritten);
	if (found.Is == CompiledShaders::State::Ready)
	{
		if (known.Key != found.Shader->Key)
		{
			if (known.OnCard.Number)
				m_Dropped.push_back(known.OnCard.Number);
			known.Key = found.Shader->Key;
			known.OnCard.Number = ++m_Count;
			known.OnCard.HasMotion = known.NewestWritten.HasMotion;
			for (size_t i = 0; i < found.Shader->Stages.size(); i++)
			{
				const std::vector<std::byte>& code = found.Shader->Stages[i];
				const auto* bytes = reinterpret_cast<const unsigned char*>(code.data());
				known.OnCard.Stages[i] = MakeShader(
					m_Device, nvrhi::ShaderType::Pixel, {EntryOf(static_cast<ShaderStage>(i)), {bytes, code.size()}});
			}
		}
		known.Graph = known.Newest;
		known.Written = known.NewestWritten;
	}
	if (!known.OnCard.Number)
		return {nullptr, found.Problem};
	Answer answer{&known.OnCard, {}};
	known.OnCard.FirstValue = static_cast<uint32_t>(m_ValueData.size());
	std::ranges::copy(ValuesOf(*known.Graph, known.Written,
						  [&](AssetId image, TextureUse use) { return placeOf(image, use, answer.HasFailedImage); }),
		std::back_inserter(m_ValueData));
	m_ValuesChanged = true;
	return answer;
}

void GraphShaders::Write(nvrhi::ICommandList* commands)
{
	if (m_ValuesChanged)
		m_Values.Write(m_Device, commands, m_ValueData.data(), m_ValueData.size());
	m_ValuesChanged = false;
}

} // namespace Engine
