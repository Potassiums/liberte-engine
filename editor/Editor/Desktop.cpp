#include "Editor/Desktop.h"

#include "Engine/Core/File.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <format>
#ifdef _WIN32
#include <windows.h>

#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <wrl/client.h>
#endif

namespace Engine::Editor
{

namespace
{

std::filesystem::path FindKnownEditor(TextEditor which); // Empty: it is not there.

std::string ToLower(std::string text)
{
	std::ranges::transform(text, text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	return text;
}

} // namespace

std::string TextEditorArguments(const std::filesystem::path& program, const std::filesystem::path& file, int line,
	const std::filesystem::path& folder)
{
	const std::string name = ToLower(PathToUtf8(program.stem())), path = PathToUtf8(file);
	const int at = std::max(1, line);
	if (name == "code" || name == "code - insiders" || name == "codium" || name == "vscodium" || name == "cursor")
		return std::format("\"{}\" --goto \"{}:{}\"", PathToUtf8(folder), path, at);
	if (name == "notepad++")
		return std::format("-n{} \"{}\"", at, path);
	if (name == "sublime_text" || name == "zed")
		return std::format("\"{}:{}\"", path, at);
	// Without a line these stay where they were in a file that is open already.
	if (name == "rider64" || name == "rider")
		return line > 0 ? std::format("--line {} \"{}\"", line, path) : std::format("\"{}\"", path);
	if (name == "devenv") // In the window that is open, if there is one.
		return std::format("/Edit \"{}\"", path) +
			   (line > 0 ? std::format(" /Command \"Edit.GoTo {}\"", line) : std::string());
	return std::format("\"{}\"", path);
}

Result<std::filesystem::path> FindTextEditor(TextEditor which, const std::string& program)
{
	std::filesystem::path found;
	const char* name = "a text editor";
	switch (which)
	{
	case TextEditor::Automatic:
		found = FindTextEditor();
		break;
	case TextEditor::VisualStudioCode:
		name = "Visual Studio Code";
		found = FindKnownEditor(which);
		break;
	case TextEditor::VisualStudio:
		name = "Visual Studio";
		found = FindKnownEditor(which);
		break;
	case TextEditor::Rider:
		name = "Rider";
		found = FindKnownEditor(which);
		break;
	case TextEditor::Other:
		name = "the program for scripts";
		std::error_code code;
		if (std::filesystem::is_regular_file(PathFromUtf8(program), code))
			found = PathFromUtf8(program);
		break;
	}
	if (found.empty())
		return Error{
			std::format(
				"{} was not found on this computer. Edit > Project Settings > Script Editor chooses another one", name),
			which == TextEditor::Other ? program : std::string()};
	return found;
}

#ifdef _WIN32

namespace
{

using Microsoft::WRL::ComPtr;

std::string DescribeResult(HRESULT result)
{
	wchar_t* text = nullptr;
	const DWORD size =
		FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
			nullptr, static_cast<DWORD>(result), 0, reinterpret_cast<wchar_t*>(&text), 0, nullptr);
	std::wstring words(text ? text : L"", size);
	LocalFree(text);
	while (!words.empty() && (words.back() == L'\n' || words.back() == L'\r' || words.back() == L'.'))
		words.pop_back();
	return words.empty() ? std::format("error {:#010x}", static_cast<uint32_t>(result)) : PathToUtf8(words);
}

// COM, for as long as one of these is there. The thread may have it already, whichever way.
class ComScope
{
public:
	ComScope()
		: m_Result(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE))
	{
	}
	~ComScope()
	{
		if (SUCCEEDED(m_Result))
			CoUninitialize();
	}
	ComScope(const ComScope&) = delete;
	ComScope& operator=(const ComScope&) = delete;

private:
	HRESULT m_Result;
};

// Stops the shell from deleting for good what does not fit into the Recycle Bin, as on a drive that has none.
class OnlyRecycle final : public IFileOperationProgressSink
{
public:
	HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override
	{
		if (id != __uuidof(IUnknown) && id != __uuidof(IFileOperationProgressSink))
		{
			*out = nullptr;
			return E_NOINTERFACE;
		}
		*out = this;
		return S_OK;
	}
	// It lives on the stack, longer than the operation.
	ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
	ULONG STDMETHODCALLTYPE Release() override { return 1; }

	HRESULT STDMETHODCALLTYPE PreDeleteItem(DWORD flags, IShellItem*) override
	{
		if (flags & TSF_DELETE_RECYCLE_IF_POSSIBLE)
			return S_OK;
		WasRefused = true;
		return E_ABORT;
	}
	HRESULT STDMETHODCALLTYPE StartOperations() override { return S_OK; }
	HRESULT STDMETHODCALLTYPE FinishOperations(HRESULT) override { return S_OK; }
	HRESULT STDMETHODCALLTYPE PreRenameItem(DWORD, IShellItem*, LPCWSTR) override { return S_OK; }
	HRESULT STDMETHODCALLTYPE PostRenameItem(DWORD, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override
	{
		return S_OK;
	}
	HRESULT STDMETHODCALLTYPE PreMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return S_OK; }
	HRESULT STDMETHODCALLTYPE PostMoveItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override
	{
		return S_OK;
	}
	HRESULT STDMETHODCALLTYPE PreCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR) override { return S_OK; }
	HRESULT STDMETHODCALLTYPE PostCopyItem(DWORD, IShellItem*, IShellItem*, LPCWSTR, HRESULT, IShellItem*) override
	{
		return S_OK;
	}
	HRESULT STDMETHODCALLTYPE PostDeleteItem(DWORD, IShellItem*, HRESULT, IShellItem*) override { return S_OK; }
	HRESULT STDMETHODCALLTYPE PreNewItem(DWORD, IShellItem*, LPCWSTR) override { return S_OK; }
	HRESULT STDMETHODCALLTYPE PostNewItem(DWORD, IShellItem*, LPCWSTR, LPCWSTR, DWORD, HRESULT, IShellItem*) override
	{
		return S_OK;
	}
	HRESULT STDMETHODCALLTYPE UpdateProgress(UINT, UINT) override { return S_OK; }
	HRESULT STDMETHODCALLTYPE ResetTimer() override { return S_OK; }
	HRESULT STDMETHODCALLTYPE PauseTimer() override { return S_OK; }
	HRESULT STDMETHODCALLTYPE ResumeTimer() override { return S_OK; }

	bool WasRefused = false;
};

std::filesystem::path Native(std::filesystem::path path)
{
	path.make_preferred(); // The shell knows no forward slashes.
	return path;
}

std::filesystem::path KnownFolder(REFKNOWNFOLDERID id)
{
	wchar_t* path = nullptr;
	std::filesystem::path folder;
	if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &path)))
		folder = path;
	CoTaskMemFree(path);
	return folder;
}

std::vector<std::filesystem::path> Ask(void* window, const std::string& title, FILEOPENDIALOGOPTIONS wanted)
{
	std::vector<std::filesystem::path> chosen;
	const ComScope com;
	ComPtr<IFileOpenDialog> dialog;
	if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))))
		return chosen;
	FILEOPENDIALOGOPTIONS options = 0;
	dialog->GetOptions(&options);
	dialog->SetOptions(options | wanted | FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR);
	dialog->SetTitle(PathFromUtf8(title).c_str());
	ComPtr<IShellItemArray> items;
	if (FAILED(dialog->Show(static_cast<HWND>(window))) || FAILED(dialog->GetResults(&items)))
		return chosen;
	DWORD count = 0;
	items->GetCount(&count);
	for (DWORD i = 0; i < count; i++)
	{
		ComPtr<IShellItem> item;
		wchar_t* path = nullptr;
		if (SUCCEEDED(items->GetItemAt(i, &item)) && SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
			chosen.emplace_back(path);
		CoTaskMemFree(path);
	}
	return chosen;
}

} // namespace

Result<void> MoveToTrash(const std::filesystem::path& path)
{
	const ComScope com;
	ComPtr<IFileOperation> operation;
	ComPtr<IShellItem> item;
	HRESULT result = CoCreateInstance(CLSID_FileOperation, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&operation));
	if (SUCCEEDED(result))
		result = operation->SetOperationFlags(FOF_ALLOWUNDO | FOF_NO_UI | FOFX_RECYCLEONDELETE | FOFX_EARLYFAILURE);
	if (SUCCEEDED(result))
		result = SHCreateItemFromParsingName(Native(path).c_str(), nullptr, IID_PPV_ARGS(&item));
	OnlyRecycle guard;
	if (SUCCEEDED(result))
		result = operation->DeleteItem(item.Get(), &guard);
	if (SUCCEEDED(result))
		result = operation->PerformOperations();
	if (guard.WasRefused)
		return Error{"cannot go to the Recycle Bin from there, so it was left alone", PathToUtf8(path)};
	BOOL wasStopped = FALSE;
	if (SUCCEEDED(result))
		operation->GetAnyOperationsAborted(&wasStopped);
	if (FAILED(result))
		return Error{"cannot go to the Recycle Bin: " + DescribeResult(result), PathToUtf8(path)};
	if (wasStopped)
		return Error{"cannot go to the Recycle Bin. Another program may be using it", PathToUtf8(path)};
	return {};
}

std::filesystem::path DownloadsFolder()
{
	return KnownFolder(FOLDERID_Downloads);
}

std::filesystem::path DocumentsFolder()
{
	return KnownFolder(FOLDERID_Documents);
}

bool HasFileQuestions()
{
	return true;
}

std::optional<std::filesystem::path> AskForFolder(void* window, const std::string& title)
{
	const std::vector<std::filesystem::path> chosen = Ask(window, title, FOS_PICKFOLDERS);
	return chosen.empty() ? std::nullopt : std::optional(chosen.front());
}

std::vector<std::filesystem::path> AskForFiles(void* window, const std::string& title)
{
	return Ask(window, title, FOS_ALLOWMULTISELECT | FOS_FILEMUSTEXIST);
}

Result<void> RevealFile(const std::filesystem::path& path)
{
	const ComScope com;
	PIDLIST_ABSOLUTE item = nullptr;
	HRESULT result = SHParseDisplayName(Native(path).c_str(), nullptr, &item, 0, nullptr);
	if (SUCCEEDED(result))
		result = SHOpenFolderAndSelectItems(item, 0, nullptr, 0);
	ILFree(item);
	return SUCCEEDED(result) ? Result<void>() : Error{"cannot be shown: " + DescribeResult(result), PathToUtf8(path)};
}

namespace
{

// Where a program has said that it is, by the name of its file. Not all of them do it in the same way.
std::filesystem::path RegisteredProgram(const wchar_t* name)
{
	const std::wstring key = std::wstring(L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\") + name;
	for (const HKEY root : {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE})
	{
		wchar_t text[1024];
		DWORD size = sizeof(text);
		if (RegGetValueW(root, key.c_str(), nullptr, RRF_RT_REG_SZ, nullptr, text, &size) != ERROR_SUCCESS)
			continue;
		std::wstring path = text;
		std::erase(path, L'"');
		if (std::error_code code; std::filesystem::is_regular_file(path, code))
			return path;
	}
	return {};
}

// `what`: an ending, or the name of a program's file.
std::filesystem::path ProgramOf(const wchar_t* what, bool isProgram)
{
	wchar_t path[1024];
	DWORD size = static_cast<DWORD>(std::size(path));
	const ASSOCF how = isProgram ? ASSOCF_INIT_BYEXENAME : ASSOCF_INIT_IGNOREUNKNOWN;
	if (FAILED(AssocQueryStringW(how, ASSOCSTR_EXECUTABLE, what, L"open", path, &size)))
		return {};
	std::error_code code;
	return std::filesystem::exists(path, code) ? std::filesystem::path(path) : std::filesystem::path();
}

Result<void> Open(const std::filesystem::path& file, const wchar_t* verb, const std::wstring& arguments)
{
	const ComScope com;
	SHELLEXECUTEINFOW info{.cbSize = sizeof(info),
		.fMask = SEE_MASK_NOASYNC,
		.lpVerb = verb,
		.lpFile = file.c_str(),
		.lpParameters = arguments.c_str(),
		.nShow = SW_SHOWNORMAL};
	if (ShellExecuteExW(&info) || GetLastError() == ERROR_CANCELLED)
		return {};
	return Error{"cannot be opened: " + DescribeResult(HRESULT_FROM_WIN32(GetLastError())), PathToUtf8(file)};
}

} // namespace

namespace
{

std::filesystem::path FindKnownEditor(TextEditor which)
{
	const wchar_t* name = which == TextEditor::VisualStudioCode ? L"Code.exe"
						  : which == TextEditor::VisualStudio   ? L"devenv.exe"
																: L"rider64.exe";
	std::filesystem::path program = RegisteredProgram(name);
	return program.empty() ? ProgramOf(name, true) : program;
}

} // namespace

std::filesystem::path FindTextEditor()
{
	std::filesystem::path program = ProgramOf(L".lua", false);
	const std::string name = ToLower(PathToUtf8(program.stem()));
	if (!program.empty() && !name.starts_with("lua") && !name.starts_with("wlua") && name != "openwith")
		return program;
	for (const wchar_t* known : {L"Code.exe", L"VSCodium.exe", L"notepad++.exe", L"sublime_text.exe"})
		if (program = ProgramOf(known, true); !program.empty())
			return program;
	if (program = ProgramOf(L".txt", false); !program.empty())
		return program;
	wchar_t folder[MAX_PATH];
	return GetWindowsDirectoryW(folder, MAX_PATH) ? std::filesystem::path(folder) / L"notepad.exe"
												  : std::filesystem::path();
}

Result<void> OpenInTextEditor(const std::filesystem::path& program, const std::filesystem::path& file, int line,
	const std::filesystem::path& folder)
{
	std::filesystem::path native = file;
	return Open(
		program, nullptr, PathFromUtf8(TextEditorArguments(program, native.make_preferred(), line, folder)).native());
}

Result<void> AskToOpen(const std::filesystem::path& file)
{
	std::filesystem::path native = file;
	return Open(native.make_preferred(), L"openas", {});
}

void TellInFront(const std::string& title, const std::string& text)
{
	MessageBoxW(nullptr, PathFromUtf8(text).c_str(), PathFromUtf8(title).c_str(), MB_OK | MB_ICONERROR);
}

void LeaveOwnConsole()
{
	DWORD others[2];
	if (GetConsoleProcessList(others, 2) == 1)
		FreeConsole();
}

#else

namespace
{

std::filesystem::path HomeFolder()
{
	const char* home = std::getenv("HOME");
	return home ? home : "";
}

} // namespace

Result<void> MoveToTrash(const std::filesystem::path& path)
{
	std::error_code code;
#ifdef __APPLE__
	const std::filesystem::path files = HomeFolder() / ".Trash";
#else
	// As freedesktop.org has it: the thing itself, and beside it a note of where it came from.
	const char* data = std::getenv("XDG_DATA_HOME");
	const std::filesystem::path trash =
		(data && *data ? std::filesystem::path(data) : HomeFolder() / ".local/share") / "Trash";
	const std::filesystem::path files = trash / "files";
	std::filesystem::create_directories(trash / "info", code);
#endif
	std::filesystem::create_directories(files, code);
	std::filesystem::path to = files / path.filename();
	for (int i = 2; std::filesystem::exists(to, code); i++)
		to = files / std::format("{} {}{}", path.stem().string(), i, path.extension().string());
	std::filesystem::rename(path, to, code);
	if (code)
		return Error{"cannot go to the trash: " + code.message(), PathToUtf8(path)};
#ifndef __APPLE__
	const auto now = std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now());
	static_cast<void>(WriteTextFile(trash / "info" / (to.filename().string() + ".trashinfo"),
		std::format("[Trash Info]\nPath={}\nDeletionDate={:%Y-%m-%dT%H:%M:%S}\n", path.string(), now)));
#endif
	return {};
}

std::filesystem::path DownloadsFolder()
{
	return HomeFolder() / "Downloads";
}

std::filesystem::path DocumentsFolder()
{
	return HomeFolder() / "Documents";
}

bool HasFileQuestions()
{
	return false;
}

std::optional<std::filesystem::path> AskForFolder(void*, const std::string&)
{
	return {};
}

std::vector<std::filesystem::path> AskForFiles(void*, const std::string&)
{
	return {};
}

Result<void> RevealFile(const std::filesystem::path& path)
{
	return Error{"cannot be shown: this is only done on Windows yet", PathToUtf8(path)};
}

namespace
{

std::filesystem::path FindKnownEditor(TextEditor)
{
	return {};
}

} // namespace

std::filesystem::path FindTextEditor()
{
	return {};
}

Result<void> OpenInTextEditor(
	const std::filesystem::path&, const std::filesystem::path& file, int, const std::filesystem::path&)
{
	return Error{"cannot be opened from here: this is only done on Windows yet", PathToUtf8(file)};
}

Result<void> AskToOpen(const std::filesystem::path& file)
{
	return Error{"cannot be opened from here: this is only done on Windows yet", PathToUtf8(file)};
}

void TellInFront(const std::string&, const std::string&) {} // It stands on the program's error output as well.

void LeaveOwnConsole() {}

#endif

} // namespace Engine::Editor
