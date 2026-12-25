#pragma once
// What the user's desktop offers around the editor: its own questions for files, its trash and its folders. All of it
// opens windows, or changes what is outside of the project, only when the user asked for that.
#include "Editor/Preferences.h"
#include "Engine/Core/Result.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace Engine::Editor
{

// Into the Recycle Bin, or what the system calls it. An error if it cannot go there: nothing is ever deleted for good.
Result<void> MoveToTrash(const std::filesystem::path& path);
std::filesystem::path DownloadsFolder(); // The user's.
std::filesystem::path DocumentsFolder();

// Whether there is a question of the system that can be asked. Without one a path has to be typed.
bool HasFileQuestions();
// `window`: the one in front of which it is asked, as the system names it. Nothing: the user changed their mind.
std::optional<std::filesystem::path> AskForFolder(void* window, const std::string& title);
std::vector<std::filesystem::path> AskForFiles(void* window, const std::string& title);
// Shows it in the system's own browser of files.
Result<void> RevealFile(const std::filesystem::path& path);
// The program that the user writes scripts in: the one that .lua files belong to, unless it would run them, else a
// known one, else that for .txt files. Empty: there is none.
std::filesystem::path FindTextEditor();
// The one that the user has chosen. `program`: its path, for TextEditor::Other. An error if it is not there.
Result<std::filesystem::path> FindTextEditor(TextEditor which, const std::string& program);
// What a program is told so that it shows this line, from 1. Not every program can: then it is only the file.
// `folder`: the project's, which some programs open as well, for the hints in it.
std::string TextEditorArguments(const std::filesystem::path& program, const std::filesystem::path& file, int line,
	const std::filesystem::path& folder);
Result<void> OpenInTextEditor(const std::filesystem::path& program, const std::filesystem::path& file, int line,
	const std::filesystem::path& folder);
Result<void> AskToOpen(const std::filesystem::path& file); // The system asks in which program.

// For a program that has a window and nothing else to say it with: why it cannot start.
void TellInFront(const std::string& title, const std::string& text);
// Windows gives every program like this one a console, also when it was started with a click. That one goes away again;
// one that it was started from stays.
void LeaveOwnConsole();

} // namespace Engine::Editor
