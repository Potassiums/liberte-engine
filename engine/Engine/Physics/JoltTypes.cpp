#include "Engine/Physics/JoltTypes.h"

#include "Engine/Core/Log.h"

#include <Jolt/Core/Factory.h>
#include <Jolt/Physics/Collision/CollisionDispatch.h>
#include <Jolt/RegisterTypes.h>

#include <cstdarg>
#include <cstdio>

namespace Engine
{

namespace
{

void Trace(const char* format, ...)
{
	char text[1024];
	va_list arguments;
	va_start(arguments, format);
	std::vsnprintf(text, sizeof(text), format, arguments);
	va_end(arguments);
	Log::Warning("Physics", "{}", text);
}

#ifdef JPH_ENABLE_ASSERTS
bool TellFailure(const char* expression, const char* message, const char* file, JPH::uint line)
{
	std::fprintf(stderr, "%s:%u: Jolt: %s %s\n", file, line, expression, message ? message : "");
	return true; // Stop there.
}
#endif

} // namespace

void PrepareJolt()
{
	[[maybe_unused]] static const bool isReady = []
	{
		JPH::RegisterDefaultAllocator();
		JPH::Trace = Trace;
		JPH_IF_ENABLE_ASSERTS(JPH::AssertFailed = TellFailure;)
		JPH::Factory::sInstance = new JPH::Factory();
		JPH::RegisterTypes();
		// Jolt cannot tell whether triangles touch triangles, and stops when it is asked. Neither side of such a pair
		// falls, but a trigger may be one: it does not notice the other.
		constexpr JPH::EShapeSubType mesh = JPH::EShapeSubType::Mesh;
		JPH::CollisionDispatch::sRegisterCollideShape(mesh, mesh,
			[](const JPH::Shape*, const JPH::Shape*, JPH::Vec3Arg, JPH::Vec3Arg, JPH::Mat44Arg, JPH::Mat44Arg,
				const JPH::SubShapeIDCreator&, const JPH::SubShapeIDCreator&, const JPH::CollideShapeSettings&,
				JPH::CollideShapeCollector&, const JPH::ShapeFilter&) {});
		JPH::CollisionDispatch::sRegisterCastShape(mesh, mesh,
			[](const JPH::ShapeCast&, const JPH::ShapeCastSettings&, const JPH::Shape*, JPH::Vec3Arg,
				const JPH::ShapeFilter&, JPH::Mat44Arg, const JPH::SubShapeIDCreator&, const JPH::SubShapeIDCreator&,
				JPH::CastShapeCollector&) {});
		return true;
	}();
}

} // namespace Engine
