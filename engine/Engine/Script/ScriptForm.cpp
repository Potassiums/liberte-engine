#include "Engine/Script/ScriptForm.h"

#include "Engine/Reflect/Value.h"

#include <algorithm>
#include <new>

namespace Engine
{

ScriptForm::ScriptForm(std::vector<ScriptValueInfo> values)
	: m_Values(std::move(values))
{
	m_Type.Kind = TypeKind::Struct;
	m_Type.Name = "Values";
	m_Type.Alignment = 1;
	for (const ScriptValueInfo& info : m_Values)
	{
		Field field = MakeField(info);
		if (info.Kind == ScriptValueKind::Choice)
		{
			Type& type = m_Choices.emplace_back(TypeOf<int64_t>());
			type.Kind = TypeKind::Enum;
			type.Name = info.Name;
			for (const std::string& choice : info.Choices)
				type.Values.push_back({choice, static_cast<int64_t>(type.Values.size()), {}});
			field.ValueType = &type;
		}
		const size_t alignment = field.ValueType->Alignment;
		field.Offset = (m_Type.Size + alignment - 1) / alignment * alignment;
		m_Type.Size = field.Offset + field.ValueType->Size;
		m_Type.Alignment = std::max(m_Type.Alignment, alignment);
		m_Type.Fields.push_back(std::move(field));
	}
	m_Type.Size = std::max<size_t>(m_Type.Size, 1);
}

ScriptForm::Filled ScriptForm::Fill(const ScriptUse* use) const
{
	auto* data = static_cast<std::byte*>(::operator new(m_Type.Size, std::align_val_t(m_Type.Alignment)));
	for (const Field& field : m_Type.Fields)
		field.ValueType->Construct(data + field.Offset);
	Filled filled(data, Free{this});
	for (size_t i = 0; i < m_Values.size(); i++)
	{
		const Field& field = m_Type.Fields[i];
		const auto read = [&](const Json& json)
		{ return FromJson(*field.ValueType, data + field.Offset, json, field.Name, &field).IsOk(); };
		const ScriptValue* set = use ? use->Find(field.Name) : nullptr;
		// What does not fit any more counts for nothing in a game either.
		if (!set || !read(ReadScriptValue(m_Values[i], set)))
			read(m_Values[i].Start);
	}
	return filled;
}

void ScriptForm::Free::operator()(std::byte* data) const
{
	for (const Field& field : From->m_Type.Fields)
		field.ValueType->Destroy(data + field.Offset);
	::operator delete(data, std::align_val_t(From->m_Type.Alignment));
}

} // namespace Engine
