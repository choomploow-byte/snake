#include "platform/windows/ConsoleControl.h"

#include <atomic>

#ifdef _WIN32
#include <windows.h>
#endif

namespace snake {

static std::atomic_bool g_interrupted = false;

#ifdef _WIN32
static BOOL WINAPI snakeConsoleHandler(DWORD signal) {
    if (signal == CTRL_C_EVENT || signal == CTRL_BREAK_EVENT) {
        g_interrupted.store(true);
        return TRUE;
    }
    return FALSE;
}
#endif

void installConsoleInterruptHandler() {
#ifdef _WIN32
    SetConsoleCtrlHandler(snakeConsoleHandler, TRUE);
#endif
}

bool consoleInterruptRequested() {
    return g_interrupted.load();
}

} // namespace snake
