#pragma once
#include "Engine/Core/Log.h"
#include "Engine/Reflect/Type.h"

namespace Engine
{

inline void Describe(EnumBuilder<LogLevel>& type)
{
	type.Name("LogLevel");
	for (const LogLevel level : {LogLevel::Debug, LogLevel::Info, LogLevel::Warning, LogLevel::Error})
		type.Value(ToString(level), level);
}

} // namespace Engine
