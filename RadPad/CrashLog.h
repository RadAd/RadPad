#pragma once

// Records unhandled errors so problems on other PCs can be diagnosed without a debugger.
namespace CrashLog
{
    // Appends a report to crash.log in RadPad's data folder (%LOCALAPPDATA%\RadPad, or the package's LocalState
    // folder when installed from the Store) and, unless a debugger is attached or RADPAD_NO_CRASH_DIALOG=1 is
    // set, shows it in a message box. Never throws.
    void Report(winrt::hstring const& message, winrt::hresult code) noexcept;

    // Full path of the log file (the folder is created if needed).
    std::wstring LogPath();
}
