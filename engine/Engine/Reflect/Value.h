#pragma once
// Values of described types: to and from JSON, comparing, and finding a part of one by its path.
#include "Engine/Reflect/Type.h"

#include <memory>
#include <new>

namespace Engine
{

Json ToJson(const Type& type, const void* value);

// Sets `value`, or leaves it untouched and says what is wrong and what would be valid. A struct has to be an object;
// fields it does not mention get their default, one that does not exist is an error. `name` is what messages call it
// ("Light.Range"). `field` gives the limits.
//
// Rotations may be written as four numbers (the quaternion x, y, z, w) or three (degrees around X, Y and Z, turning
// around Z first, then X, then Y).
Result<void> FromJson(
	const Type& type, void* value, const Json& json, const std::string& name, const Field* field = nullptr);

// The same for a struct that was written as an older version of its type: it is brought to the present one first.
Result<void> FromVersionedJson(const Type& type, void* value, int version, const Json& json, const std::string& name);

// Changes fields of a struct, all or none. `values` is an object: the path of each field, as in FindValue below, with
// its new value: {"Position.y": 2, "Scale": [1, 1, 1]}. A path to an element that is found by its key makes one that is
// not there yet, and null takes it away.
Result<void> SetFields(const Type& type, void* value, const Json& values, const std::string& name);

// Exactly equal, as opposed to nearly.
bool AreEqual(const Type& type, const void* a, const void* b);

// What of a struct is not as it was, as SetFields takes it: {"Position": [0, 2, 0], "List[1].IsOn": false}. As little
// as possible, but a list that got longer or shorter counts as a whole if its elements have no keys, and so do numbers
// that belong together.
Json FindChanges(const Type& type, const void* before, const void* now);
// The same for changes that were found in an older version of the type. Only fields of the struct itself are brought to
// the present one: upgrades know nothing of paths.
Result<Json> UpgradeChanges(const Type& type, int version, const Json& changes, const std::string& name);

template <class T>
Json ToJson(const T& value)
{
	return ToJson(TypeOf<T>(), &value);
}

template <class T>
Result<T> FromJson(const Json& json, const std::string& name)
{
	T value{};
	if (const Result<void> good = FromJson(TypeOf<T>(), &value, json, name); !good)
		return good.GetError();
	return value;
}

struct ValueRef
{
	const Type* ValueType = nullptr;
	void* Value = nullptr;
	const Field* Limits = nullptr; // The field it is, or is a part of.
};

// "Position", "Position.y", "Color.r", "Keys[2].Time", and "Values[Speed]" where FieldOptions::KeyedBy allows it.
// `name` as above.
Result<ValueRef> FindValue(const Type& type, void* value, std::string_view path, const std::string& name);

// Whether a field of this struct counts, as its others are set: see FieldOptions::GoesWith.
bool Counts(const Type& type, const Field& field, const void* value);

// What a whole number of this type can be. The upper half of an unsigned one of 64 bits is left out: JSON has it not.
std::pair<int64_t, int64_t> IntegerRange(const Type& type);

// Whether a value of this type can have any for the next function.
bool CanNameEntities(const Type& type);
// Every reference to an entity anywhere in it, except inside Json values, whose meaning only their owner knows.
void ForEachEntityId(const Type& type, void* value, const std::function<void(EntityId&)>& run);

// Asks about every asset that is named anywhere in it, with the kind that is wanted there. Ends at the first error, to
// which the place is added: "MeshRenderer.Materials[1]: ...".
Result<void> CheckAssets(const Type& type, const void* value,
	const std::function<Result<void>(AssetId id, const std::string& kind)>& check, const std::string& name,
	const Field* field = nullptr);

// What may be written there: "a number of at least 0 (m)", "one of Low, Medium or High".
std::string DescribeValid(const Type& type, const Field* field = nullptr);

// A value of a type that is known only at run time.
class AnyValue
{
public:
	explicit AnyValue(const Type& type); // The default value.
	AnyValue(const Type& type, const void* copyFrom);
	AnyValue(AnyValue&&) = default;
	AnyValue& operator=(AnyValue&& other);
	~AnyValue();

	const Type& GetType() const { return *m_Type; }
	void* Data() { return m_Memory.get(); }
	const void* Data() const { return m_Memory.get(); }

private:
	struct Free
	{
		std::align_val_t Alignment;
		void operator()(std::byte* memory) const { ::operator delete(memory, Alignment); }
	};
	const Type* m_Type;
	std::unique_ptr<std::byte, Free> m_Memory;
};

} // namespace Engine
