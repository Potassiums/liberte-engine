#include "Editor/ShaderGraph/ShaderCompiler.h"

#include "Engine/Core/File.h"
#include "Engine/Core/Text.h"
#include "Engine/Platform/Folders.h"

#include <algorithm>
#include <format>
#include <optional>

#ifdef HAS_DXC_LIBRARY
#ifdef _WIN32
#include <windows.h>

#include <objidl.h>
#else
#include <dlfcn.h>
#endif
#include <dxcapi.h>

#include <Embedded/Common.h>
#include <Embedded/Graph.h>
#include <Embedded/GraphParts.h>
#include <Embedded/Lighting.h>
#include <Embedded/NodePicture.h>
#include <Embedded/Scene.h>
#include <Embedded/SharedTypes.h>
#include <Embedded/ShownSurface.h>
#include <Embedded/Surface.h>
#endif

namespace Engine::Editor
{

#ifndef HAS_DXC_LIBRARY

ShaderOutcome CompileGraph(const std::string&, const char*, const WrittenShader&)
{
	return {{}, {{0, 0, "This editor was built without a shader compiler"}}};
}

#else

namespace
{

constexpr const char* s_WrittenFile = "Written.hlsli";

template <class T>
class Counted // A COM object that is let go of at the end.
{
public:
	Counted() = default;
	Counted(const Counted&) = delete;
	Counted& operator=(const Counted&) = delete;
	~Counted()
	{
		if (m_Object)
			m_Object->Release();
	}
	T** operator&() { return &m_Object; }
	T* operator->() const { return m_Object; }
	operator T*() const { return m_Object; }

private:
	T* m_Object = nullptr;
};

// Null when it cannot be opened; `problem` then says why. It stays open.
DxcCreateInstanceProc OpenCompiler(std::string& problem)
{
#ifdef _WIN32
	constexpr const char* name = "dxcompiler.dll";
	DWORD before = 0;
	SetThreadErrorMode(SEM_FAILCRITICALERRORS, &before); // Windows shall not open a window about it.
	const HMODULE library = LoadLibraryExW((ProgramFolder() / name).c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
	SetThreadErrorMode(before, nullptr);
	void* found = library ? reinterpret_cast<void*>(GetProcAddress(library, "DxcCreateInstance")) : nullptr;
#else
#ifdef __APPLE__
	constexpr const char* name = "libdxcompiler.dylib";
#else
	constexpr const char* name = "libdxcompiler.so";
#endif
	void* library = dlopen((ProgramFolder() / name).c_str(), RTLD_NOW | RTLD_LOCAL);
	void* found = library ? dlsym(library, "DxcCreateInstance") : nullptr;
#endif
	if (!found)
		problem = std::format(
			"The shader compiler, {}, has to lie beside the editor, in {}", name, PathToUtf8(ProgramFolder()));
	return reinterpret_cast<DxcCreateInstanceProc>(found);
}

std::string_view TextOf(std::span<const unsigned char> bytes)
{
	return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

std::optional<std::string_view> SourceOf(std::string_view name)
{
	const std::pair<std::string_view, std::span<const unsigned char>> sources[] = {
		{"Common.hlsli", Embedded::s_Common},
		{"SharedTypes.hlsli", Embedded::s_SharedTypes},
		{"Scene.hlsli", Embedded::s_Scene},
		{"Surface.hlsli", Embedded::s_Surface},
		{"Lighting.hlsli", Embedded::s_Lighting},
		{"ShownSurface.hlsli", Embedded::s_ShownSurface},
		{"Graph.hlsli", Embedded::s_GraphParts},
		{"Graph.hlsl", Embedded::s_Graph},
		{"NodePicture.hlsl", Embedded::s_NodePicture},
	};
	for (const auto& [file, bytes] : sources)
		if (file == name)
			return TextOf(bytes);
	return {};
}

// Gives out the engine's own files and nothing else: what somebody writes into an Expression cannot read the disk.
class OwnFiles final : public IDxcIncludeHandler
{
public:
	OwnFiles(IDxcUtils* utils, std::string_view written)
		: m_Utils(utils),
		  m_Written(written)
	{
	}
	HRESULT STDMETHODCALLTYPE LoadSource(LPCWSTR path, IDxcBlob** source) override
	{
		*source = nullptr;
		const std::string name = PathToUtf8(std::filesystem::path(path).filename());
		const std::optional<std::string_view> text = name == s_WrittenFile ? m_Written : SourceOf(name);
		if (!text)
			return E_FAIL;
		IDxcBlobEncoding* blob = nullptr;
		const HRESULT result = m_Utils->CreateBlob(text->data(), static_cast<UINT32>(text->size()), DXC_CP_UTF8, &blob);
		*source = blob;
		return result;
	}
	// It lies on the stack for as long as it is needed.
	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void** object) override
	{
		*object = nullptr;
		return E_NOINTERFACE;
	}
	ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
	ULONG STDMETHODCALLTYPE Release() override { return 1; }

private:
	IDxcUtils* m_Utils;
	std::string_view m_Written;
};

std::vector<std::wstring> OptionsOfBuild()
{
	std::vector<std::wstring> options;
	std::string_view all = ENGINE_SHADER_FLAGS;
	while (!all.empty())
	{
		const size_t end = std::min(all.find(' '), all.size());
		const std::string_view option = all.substr(0, end);
		all.remove_prefix(std::min(end + 1, all.size()));
		if (option != "-WX") // Somebody's own lines may be careless.
			options.emplace_back(option.begin(), option.end());
	}
	return options;
}

// "Written.hlsli:12:5: error: use of undeclared identifier 'x'", with other lines between that show the place.
std::vector<ShaderProblem> ReadProblems(std::string_view text, const WrittenShader& written)
{
	std::vector<ShaderProblem> problems;
	while (!text.empty())
	{
		const size_t end = std::min(text.find('\n'), text.size());
		const std::string_view line = text.substr(0, end);
		text.remove_prefix(std::min(end + 1, text.size()));
		constexpr std::string_view mark = "error: ";
		const size_t at = line.find(mark);
		if (at == std::string_view::npos)
			continue;
		ShaderProblem problem;
		problem.Message = line.substr(at + mark.size());
		problem.Message[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(problem.Message[0])));
		const std::string file = std::string(s_WrittenFile) + ":";
		if (const size_t place = line.substr(0, at).rfind(file); place != std::string_view::npos)
		{
			const std::string_view number = line.substr(place + file.size());
			problem.Line = static_cast<int>(ParseReal(number.substr(0, number.find(':'))).value_or(0));
			if (problem.Line > 0 && static_cast<size_t>(problem.Line) <= written.NodeOfLine.size())
				problem.Node = written.NodeOfLine[static_cast<size_t>(problem.Line) - 1];
		}
		// The same place is often complained about twice in other words.
		if (std::ranges::none_of(problems, [&](const ShaderProblem& other)
				{ return other.Line == problem.Line && (problem.Line > 0 || other.Message == problem.Message); }))
			problems.push_back(std::move(problem));
	}
	if (problems.empty())
		problems.push_back({0, 0, "The shader compiler failed and does not say why"});
	return problems;
}

} // namespace

ShaderOutcome CompileGraph(const std::string& file, const char* entry, const WrittenShader& written)
{
	static std::string s_Problem;
	static const DxcCreateInstanceProc s_Create = OpenCompiler(s_Problem);
	static const std::vector<std::wstring> s_Options = OptionsOfBuild();
	const auto failed = [](std::string message) { return ShaderOutcome{{}, {{0, 0, std::move(message)}}}; };
	if (!s_Create)
		return failed(s_Problem);
	Counted<IDxcUtils> utils;
	Counted<IDxcCompiler3> compiler;
	if (FAILED(s_Create(CLSID_DxcUtils, IID_PPV_ARGS(&utils))) ||
		FAILED(s_Create(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler))))
		return failed("The shader compiler beside the editor is not the one it was built with");

	const std::string_view source = *SourceOf(file);
	const std::wstring wideFile(file.begin(), file.end()), wideEntry(entry, entry + std::string_view(entry).size());
	std::vector<const wchar_t*> arguments{wideFile.c_str(), L"-T", L"ps_6_6", L"-E", wideEntry.c_str()};
	for (const std::wstring& option : s_Options)
		arguments.push_back(option.c_str());
	const DxcBuffer buffer{source.data(), source.size(), DXC_CP_UTF8};
	OwnFiles files(utils, written.Code);
	Counted<IDxcResult> result;
	HRESULT status = E_FAIL;
	if (FAILED(compiler->Compile(
			&buffer, arguments.data(), static_cast<UINT32>(arguments.size()), &files, IID_PPV_ARGS(&result))) ||
		FAILED(result->GetStatus(&status)))
		return failed("The shader compiler failed and does not say why");
	if (FAILED(status))
	{
		Counted<IDxcBlobUtf8> messages;
		if (FAILED(result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&messages), nullptr)) || !messages)
			return {{}, ReadProblems({}, written)};
		return {{}, ReadProblems({messages->GetStringPointer(), messages->GetStringLength()}, written)};
	}
	Counted<IDxcBlob> code;
	if (FAILED(result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&code), nullptr)) || !code || code->GetBufferSize() == 0)
		return {{}, ReadProblems({}, written)};
	const auto* bytes = static_cast<const std::byte*>(code->GetBufferPointer());
	return {{bytes, bytes + code->GetBufferSize()}, {}};
}

#endif

} // namespace Engine::Editor
