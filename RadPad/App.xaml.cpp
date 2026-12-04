#include "pch.h"
#include "App.xaml.h"
#include "MainWindow.xaml.h"
#include "Instance.h"
#include "CrashLog.h"

using namespace winrt;
using namespace Microsoft::UI::Xaml;

namespace winrt::RadPad::implementation
{
    App::App()
    {
        // Any error WinUI reports as unhandled is logged to crash.log in RadPad's data folder and shown in a
        // message box (or breaks into the debugger). The app then closes as before.
        UnhandledException([](IInspectable const&, UnhandledExceptionEventArgs const& e)
        {
            auto errorMessage = e.Message();
            CrashLog::Report(errorMessage, e.Exception());
            if (IsDebuggerPresent())
                __debugbreak();
        });
    }

    // True if the first command-line argument is the given switch, as --name, -name or /name.
    static bool HasSwitch(wchar_t const* name)
    {
        int argc = 0;
        bool found = false;
        if (auto argv = CommandLineToArgvW(GetCommandLineW(), &argc))
        {
            if (argc > 1)
            {
                std::wstring_view arg = argv[1];
                while (!arg.empty() && (arg.front() == L'-' || arg.front() == L'/'))
                    arg.remove_prefix(1);
                found = !arg.empty() && _wcsicmp(std::wstring(arg).c_str(), name) == 0;
            }
            LocalFree(argv);
        }
        return found;
    }

    void App::OnLaunched([[maybe_unused]] LaunchActivatedEventArgs const& e)
    {
        // --test-crash: fail on purpose to check that crash logging works on this PC. Checked first, so it
        // isn't sent to another window as a file name.
        if (HasSwitch(L"test-crash"))
            throw hresult_error(E_FAIL, L"Test crash requested with --test-crash.");

        // Files on the command line open in a window already open on this virtual desktop, if there is one.
        if (instance::ForwardCommandLineToExistingWindow())
        {
            Exit();
            return;
        }

        instance::SetProcessAppId();
        m_window = make<MainWindow>();
        m_window.Activate();
    }
}
