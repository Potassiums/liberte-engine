#pragma once

namespace Engine
{

// Failed assertions, abort and crashes of this program are written to the standard error stream. Windows would
// otherwise open a dialog, which nobody may be there to answer: in tests, in the headless editor, on a server. Every
// program calls this first. What happens before main, a DLL that is missing, is out of its reach: see tests/Starter.
void SendFailuresToStderr();

} // namespace Engine
