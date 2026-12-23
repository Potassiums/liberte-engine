#pragma once
// What a function returns that can fail because of something outside the program: a file, a device, a user's content.
// Mistakes in the program itself are asserts.
#include <cassert>
#include <optional>
#include <string>
#include <utility>
#include <variant>

namespace Engine
{

struct Error
{
	std::string Message;
	std::string File; // Empty: it is not about a file.
	int Line = 0;     // From 1; 0: not known.
	int Column = 0;

	// "Scenes/Main.scene:12:5: unknown component 'Lihgt'"
	std::string Describe() const;
};

template <class T>
class [[nodiscard]] Result
{
public:
	Result(T value)
		: m_Value(std::in_place_index<0>, std::move(value))
	{
	}
	Result(Error error)
		: m_Value(std::in_place_index<1>, std::move(error))
	{
	}

	bool IsOk() const { return m_Value.index() == 0; }
	explicit operator bool() const { return IsOk(); }

	T& Value()
	{
		assert(IsOk());
		return std::get<0>(m_Value);
	}
	const T& Value() const
	{
		assert(IsOk());
		return std::get<0>(m_Value);
	}
	T Take() { return std::move(Value()); }
	T& operator*() { return Value(); }
	const T& operator*() const { return Value(); }
	T* operator->() { return &Value(); }
	const T* operator->() const { return &Value(); }

	const Error& GetError() const
	{
		assert(!IsOk());
		return std::get<1>(m_Value);
	}

private:
	std::variant<T, Error> m_Value;
};

template <>
class [[nodiscard]] Result<void>
{
public:
	Result() = default;
	Result(Error error)
		: m_Error(std::move(error))
	{
	}

	bool IsOk() const { return !m_Error; }
	explicit operator bool() const { return IsOk(); }
	const Error& GetError() const
	{
		assert(m_Error);
		return *m_Error;
	}

private:
	std::optional<Error> m_Error;
};

} // namespace Engine
