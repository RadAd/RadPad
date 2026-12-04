#include "pch.h"
#include "CrashLog.h"
#include "Instance.h"
#include "Version.h"

#include <cstdarg>
#include <winrt/Microsoft.Windows.ApplicationModel.WindowsAppRuntime.h>
#include <WindowsAppSDK-VersionInfo.h>

namespace
{
    std::wstring Format(wchar_t const* format, ...)
    {
        wchar_t buffer[512]{};
        va_list args;
        va_start(args, format);
        _vsnwprintf_s(buffer, _TRUNCATE, format, args);
        va_end(args);
        return buffer;
    }

    std::wstring ModulePath(HMODULE module)
    {
        wchar_t path[MAX_PATH * 2]{};
        GetModuleFileNameW(module, path, ARRAYSIZE(path));
        return path;
    }

    std::wstring WindowsVersion()
    {
        // RtlGetVersion reports the real version (GetVersionEx is affected by compatibility shims).
        using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
        auto rtlGetVersion = reinterpret_cast<RtlGetVersionFn>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion"));
        OSVERSIONINFOW info{ sizeof(info) };
        if (!rtlGetVersion || rtlGetVersion(&info) != 0)
            return L"unknown";
        return Format(L"%lu.%lu.%lu", info.dwMajorVersion, info.dwMinorVersion, info.dwBuildNumber);
    }

    std::wstring WindowsAppSdkInfo()
    {
        // The release RadPad was built with, from the SDK's header. RuntimeInfo gives the version of the shared
        // runtime package; a self-contained build doesn't use that, but its own copy, of the same release, from
        // RadPad's folder (so RuntimeInfo and ReleaseInfo report nothing and 0.0.0 there).
        std::wstring built = Format(L"%d.%d.%d", WINDOWSAPPSDK_RELEASE_MAJOR, WINDOWSAPPSDK_RELEASE_MINOR, WINDOWSAPPSDK_RELEASE_PATCH);
#ifdef MICROSOFT_WINDOWSAPPSDK_SELFCONTAINED
        return L"built with " + built + L", self-contained";
#else
        using namespace winrt::Microsoft::Windows::ApplicationModel::WindowsAppRuntime;
        std::wstring running = L"unknown";
        try { running = RuntimeInfo::AsString(); } catch (...) {}
        return L"built with " + built + L", running " + running;
#endif
    }

    std::wstring XamlLocation()
    {
        // Shows whether WinUI came from the app folder (self-contained) or the shared runtime.
        HMODULE xaml = GetModuleHandleW(L"Microsoft.UI.Xaml.dll");
        return xaml ? ModulePath(xaml) : L"not loaded";
    }

    std::string ToUtf8(std::wstring const& text)
    {
        if (text.empty())
            return {};
        int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
        std::string result(static_cast<size_t>(size), '\0');
        WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), size, nullptr, nullptr);
        return result;
    }

    bool AppendToFile(std::wstring const& path, std::wstring const& text)
    {
        HANDLE file = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE)
            return false;
        std::string utf8 = ToUtf8(text);
        DWORD written = 0;
        bool ok = WriteFile(file, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr) && written == utf8.size();
        CloseHandle(file);
        return ok;
    }

    // The same folder as settings.ini (see AppDataFolder in MainWindowHelpers.h).
    std::wstring LogFolder()
    {
        if (instance::IsPackaged())
        {
            try
            {
                return std::wstring(winrt::Windows::Storage::ApplicationData::Current().LocalFolder().Path());
            }
            catch (...)
            {
                return {};
            }
        }
        PWSTR localAppData = nullptr;
        if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData)))
            return {};
        std::wstring folder = std::wstring(localAppData) + L"\\RadPad";
        CoTaskMemFree(localAppData);
        CreateDirectoryW(folder.c_str(), nullptr);
        return folder;
    }
}

namespace CrashLog
{
    std::wstring LogPath()
    {
        std::wstring folder = LogFolder();
        return folder.empty() ? L"crash.log" : folder + L"\\crash.log";
    }

    void Report(winrt::hstring const& message, winrt::hresult code) noexcept
    {
        try
        {
            SYSTEMTIME now{};
            GetLocalTime(&now);

#ifdef _DEBUG
            constexpr wchar_t buildType[] = L"Debug";
#else
            constexpr wchar_t buildType[] = L"Release";
#endif
            uint32_t hr = static_cast<uint32_t>(static_cast<int32_t>(code));
            std::wstring text = std::wstring(message);
            if (text.empty())
                text = L"(no message)";

            std::wstring report =
                Format(L"==== %04u-%02u-%02u %02u:%02u:%02u ====\r\n", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond) +
                L"Error:             " + text + L"\r\n" +
                Format(L"HRESULT:           0x%08X\r\n", hr) +
                L"App:               " + ModulePath(nullptr) + L" (version " _CRT_WIDE(RADPAD_VERSION_STRING) L", " + buildType +
                    L" build, compiled " _CRT_WIDE(__DATE__) L" " _CRT_WIDE(__TIME__) + (instance::IsPackaged() ? L", packaged" : L"") + L")\r\n" +
                L"Command line:      " + GetCommandLineW() + L"\r\n" +
                L"Windows:           " + WindowsVersion() + L"\r\n" +
                L"Windows App SDK:   " + WindowsAppSdkInfo() + L"\r\n" +
                L"Microsoft.UI.Xaml: " + XamlLocation() + L"\r\n\r\n";

            std::wstring path = LogPath();
            bool saved = AppendToFile(path, report);

            if (IsDebuggerPresent())
                return; // the caller breaks into the debugger instead

            wchar_t noDialog[8]{};
            if (GetEnvironmentVariableW(L"RADPAD_NO_CRASH_DIALOG", noDialog, ARRAYSIZE(noDialog)) && wcscmp(noDialog, L"1") == 0)
                return;

            std::wstring box = L"RadPad has stopped because of an unexpected error:\n\n" + text +
                               Format(L"\n(0x%08X)\n\n", hr) +
                               (saved ? L"Details were saved to:\n" + path : L"The details could not be saved to:\n" + path);
            MessageBoxW(nullptr, box.c_str(), L"RadPad", MB_OK | MB_ICONERROR | MB_TOPMOST | MB_SETFOREGROUND);
        }
        catch (...)
        {
            // Never let crash reporting itself throw.
        }
    }
}
