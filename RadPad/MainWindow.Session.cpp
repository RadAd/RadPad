#include "pch.h"
#include "MainWindowHelpers.h"

// Keeping a copy of the window's tabs on disk, so they can be restored after Windows ends the session (shut down,
// restart, sign out, or an installer closing RadPad through Restart Manager), RadPad crashes or is killed, or the
// power goes.
//
// While a window is open it autosaves: every few seconds, each tab worth keeping (all but blank new ones) that has
// changed is written with WriteTabFile to Sessions\<id>.live-<process id> in RadPad's data folder, unsaved changes
// and undo history included, and session.ini there lists the tabs in order with the window's position, state and
// virtual desktop. Closing the window normally deletes the folder.
//
// Each window registers "RadPad.exe /restore <id>" with Windows as the command to restart it with. When Windows
// ends the session, the window autosaves once more and renames its folder to Sessions\<id>. If Windows restarts
// RadPad (Settings > Accounts > Sign-in options > "Automatically save my restartable apps"), the new window
// restores it. Otherwise, and after a crash (when the folder is left as <id>.live-<process id> with no RadPad
// running under that id), the next RadPad started restores every such session: the first in its own window, the others in new
// windows.
//
// A session is claimed by renaming its folder to <id>.restoring-<process id>, so two windows never restore the same
// one; a claim left by a process that has gone is taken over. Once its tabs are open, the folder becomes the
// restoring window's own autosave folder.
namespace winrt::RadPad::implementation
{
    namespace
    {
        constexpr wchar_t SessionFile[] = L"session.ini";
        constexpr wchar_t RestoringSuffix[] = L".restoring-";
        constexpr wchar_t LiveSuffix[] = L".live-";
        constexpr auto AutosaveInterval = std::chrono::seconds(3);

        std::wstring GuidString(GUID const& guid)
        {
            wchar_t text[40]{};
            return StringFromGUID2(guid, text, ARRAYSIZE(text)) ? text : L"";
        }

        std::wstring NewGuidString()
        {
            GUID guid{};
            check_hresult(CoCreateGuid(&guid));
            return GuidString(guid);
        }

        // The id in its standard form, or empty if text isn't one (so it can't name another folder).
        std::wstring CanonicalSessionId(std::wstring const& text)
        {
            GUID guid{};
            return SUCCEEDED(IIDFromString(text.c_str(), &guid)) ? GuidString(guid) : L"";
        }

        std::wstring SessionsFolder()
        {
            auto folder = AppDataFolder();
            if (folder.empty())
            {
                return {};
            }
            folder += L"\\Sessions";
            CreateDirectoryW(folder.c_str(), nullptr);
            return folder;
        }

        void RemoveFolder(std::wstring const& folder)
        {
            std::error_code error;
            std::filesystem::remove_all(folder, error);
        }

        bool FolderExists(std::wstring const& folder)
        {
            DWORD attributes = GetFileAttributesW(folder.c_str());
            return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
        }

        // Whether the process that named a session folder is still running RadPad. Windows reuses process ids,
        // so a running process with that id that's another program doesn't count. When that can't be told (the
        // process can't be opened or asked, as an elevated one can't), it's taken to be RadPad, so its tabs are
        // left alone.
        bool RadPadIsRunning(DWORD processId)
        {
            handle process{ OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, processId) };
            if (!process)
            {
                return GetLastError() != ERROR_INVALID_PARAMETER; // no process has that id
            }
            if (WaitForSingleObject(process.get(), 0) != WAIT_TIMEOUT)
            {
                return false; // ended, though something still holds it open
            }
            wchar_t path[MAX_PATH * 2]{};
            DWORD size = ARRAYSIZE(path);
            wchar_t own[MAX_PATH * 2]{};
            if (!QueryFullProcessImageNameW(process.get(), 0, path, &size) || !GetModuleFileNameW(nullptr, own, ARRAYSIZE(own)))
            {
                return true;
            }
            // By file name, so any copy of RadPad counts (a Debug build and an installed one, say).
            return _wcsicmp(PathFindFileNameW(path), PathFindFileNameW(own)) == 0;
        }

        std::wstring LiveFolder(std::wstring const& root, std::wstring const& id)
        {
            return root + L"\\" + id + LiveSuffix + std::to_wstring(GetCurrentProcessId());
        }

        // Renames Sessions\<folderName> to <id>.restoring-<this process>, and returns its new path, or empty if
        // another process got there first.
        std::wstring ClaimSession(std::wstring const& root, std::wstring const& folderName, std::wstring const& id)
        {
            auto claimed = root + L"\\" + id + RestoringSuffix + std::to_wstring(GetCurrentProcessId());
            return MoveFileExW((root + L"\\" + folderName).c_str(), claimed.c_str(), 0) ? claimed : L"";
        }

        // Saved sessions no window has: Sessions\<id>, left when Windows ended the session, or <id>.live-<process>
        // or <id>.restoring-<process> where that process has gone (it crashed, or was killed). Returns each one's
        // folder name and id.
        std::vector<std::pair<std::wstring, std::wstring>> UnclaimedSessions(std::wstring const& root)
        {
            std::vector<std::pair<std::wstring, std::wstring>> sessions;
            std::error_code error;
            for (auto const& entry : std::filesystem::directory_iterator(root, error))
            {
                if (!entry.is_directory(error))
                {
                    continue;
                }
                std::wstring name = entry.path().filename().wstring();
                auto dot = name.find(L'.');
                std::wstring id = CanonicalSessionId(name.substr(0, dot));
                if (id.empty())
                {
                    continue;
                }
                if (dot == std::wstring::npos)
                {
                    sessions.emplace_back(name, id);
                    continue;
                }
                for (auto suffix : { LiveSuffix, RestoringSuffix })
                {
                    if (name.compare(dot, wcslen(suffix), suffix) == 0)
                    {
                        auto processId = static_cast<DWORD>(wcstoul(name.c_str() + dot + wcslen(suffix), nullptr, 10));
                        if (processId != 0 && processId != GetCurrentProcessId() && !RadPadIsRunning(processId))
                        {
                            sessions.emplace_back(name, id);
                        }
                    }
                }
            }
            return sessions;
        }

        // Writes the keys to path as an ini file, all at once: to a temporary file first, which then replaces it.
        bool WriteIniFile(std::wstring const& path, std::vector<std::tuple<wchar_t const*, std::wstring, std::wstring>> const& entries)
        {
            auto temporary = path + L".tmp";
            DeleteFileW(temporary.c_str());
            for (auto const& [section, key, value] : entries)
            {
                if (!WritePrivateProfileStringW(section, key.c_str(), value.c_str(), temporary.c_str()))
                {
                    DeleteFileW(temporary.c_str());
                    return false;
                }
            }
            WritePrivateProfileStringW(nullptr, nullptr, nullptr, temporary.c_str()); // flush the profile cache
            if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            {
                DeleteFileW(temporary.c_str());
                return false;
            }
            return true;
        }
    }

    void MainWindow::StartSession()
    {
        m_sessionId = NewGuidString();

        // Only for the session ending. After a crash, the next RadPad started restores the tabs anyway.
        std::wstring restart = std::wstring(instance::RestoreArgument) + L" " + m_sessionId;
        RegisterApplicationRestart(restart.c_str(), RESTART_NO_CRASH | RESTART_NO_HANG);
        SetWindowSubclass(WindowHandle(), SessionWindowProc, 2, reinterpret_cast<DWORD_PTR>(this));

        // Which saved session, if any, this window restores: the one on the command line (from Windows
        // restarting RadPad), or else any left from Windows ending the session or RadPad crashing.
        auto root = SessionsFolder();
        if (root.empty())
        {
            return;
        }
        int argc = 0;
        auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        if (!argv)
        {
            return;
        }
        // "/restore <id>" from Windows, for Sessions\<id>; "/restore <id> <process>" from another RadPad, which
        // has claimed the folder for this window, as <id>.restoring-<process>.
        bool restoreArgument = (argc == 3 || argc == 4) && _wcsicmp(argv[1], instance::RestoreArgument) == 0;
        bool tabArgument = argc > 1 && _wcsicmp(argv[1], instance::TabArgument) == 0;
        std::wstring requested = restoreArgument ? CanonicalSessionId(argv[2]) : L"";
        std::wstring requestedFolder = requested;
        if (restoreArgument && argc == 4)
        {
            auto processId = wcstoul(argv[3], nullptr, 10);
            requestedFolder = processId != 0 ? requested + RestoringSuffix + std::to_wstring(processId) : L"";
        }
        LocalFree(argv);

        if (restoreArgument)
        {
            if (!requested.empty() && !requestedFolder.empty())
            {
                m_restoreFolder = ClaimSession(root, requestedFolder, requested);
            }
        }
        else if (!tabArgument)
        {
            std::wstring exe = instance::IsPackaged() ? ExecutionAliasPath() : ExePath();
            for (auto const& [folderName, id] : UnclaimedSessions(root))
            {
                if (m_restoreFolder.empty())
                {
                    m_restoreFolder = ClaimSession(root, folderName, id);
                }
                else
                {
                    // Another window for each of the others. It's claimed for that window first, so another RadPad
                    // starting now can't start one for it too; the new window claims it from this process. Should
                    // this process end before then, it's left as one no window has, for the next RadPad.
                    auto claimed = ClaimSession(root, folderName, id);
                    if (claimed.empty())
                    {
                        continue;
                    }
                    std::wstring parameters = std::format(L"{} {} {}", instance::RestoreArgument, id, GetCurrentProcessId());
                    if (reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, nullptr, exe.c_str(), parameters.c_str(), nullptr, SW_SHOWNORMAL)) <= 32)
                    {
                        MoveFileExW(claimed.c_str(), (root + L"\\" + id).c_str(), 0);
                    }
                }
            }
        }
        if (m_restoreFolder.empty())
        {
            return;
        }

        // The window's position and size, set now so it opens there. Maximizing waits until it's shown.
        auto ini = m_restoreFolder + L"\\" + SessionFile;
        WINDOWPLACEMENT placement{ sizeof(placement) };
        placement.rcNormalPosition = {
            static_cast<LONG>(GetPrivateProfileIntW(L"Window", L"Left", 0, ini.c_str())),
            static_cast<LONG>(GetPrivateProfileIntW(L"Window", L"Top", 0, ini.c_str())),
            static_cast<LONG>(GetPrivateProfileIntW(L"Window", L"Right", 0, ini.c_str())),
            static_cast<LONG>(GetPrivateProfileIntW(L"Window", L"Bottom", 0, ini.c_str())) };
        if (placement.rcNormalPosition.right > placement.rcNormalPosition.left && placement.rcNormalPosition.bottom > placement.rcNormalPosition.top)
        {
            placement.showCmd = SW_HIDE;
            SetWindowPlacement(WindowHandle(), &placement);
        }
        m_restoreMaximized = GetPrivateProfileIntW(L"Window", L"Maximized", 0, ini.c_str()) != 0;
    }

    void MainWindow::RestoreSessionTabs()
    {
        auto folder = std::exchange(m_restoreFolder, {});
        if (!folder.empty())
        {
            auto ini = folder + L"\\" + SessionFile;
            int count = static_cast<int>(GetPrivateProfileIntW(L"Session", L"Tabs", 0, ini.c_str()));
            int selected = static_cast<int>(GetPrivateProfileIntW(L"Session", L"Selected", 0, ini.c_str()));

            int failed = 0;
            std::vector<std::pair<std::shared_ptr<Document>, std::wstring>> restored;
            // The selected tab, or if it couldn't be read the one before it (the first after it if there's none).
            // Not by index, as tabs that couldn't be read are left out.
            std::shared_ptr<Document> selectedDoc;
            for (int i = 0; i < count; ++i)
            {
                wchar_t name[64]{};
                GetPrivateProfileStringW(L"Session", std::format(L"Tab{}", i).c_str(), L"", name, ARRAYSIZE(name), ini.c_str());
                auto doc = *name && !wcspbrk(name, L"\\/:") ? ReadTabFile(folder + L"\\" + name, std::nullopt, nullptr) : nullptr;
                if (doc)
                {
                    restored.emplace_back(doc, name);
                    if (i <= selected || !selectedDoc)
                    {
                        selectedDoc = doc;
                    }
                }
                else
                {
                    ++failed;
                }
            }
            uint32_t selectedIndex = 0;
            if (selectedDoc && Tabs().TabItems().IndexOf(selectedDoc->Tab, selectedIndex))
            {
                SelectTabAt(static_cast<int>(selectedIndex));
            }

            // Maximized and minimized now it's shown. A window minimized from maximized comes back maximized.
            auto presenter = AppWindow().Presenter().try_as<OverlappedPresenter>();
            if (presenter && m_restoreMaximized)
            {
                presenter.Maximize();
            }
            MoveToSavedDesktop(ini);
            if (presenter && GetPrivateProfileIntW(L"Window", L"Minimized", 0, ini.c_str()) != 0)
            {
                presenter.Minimize();
            }

            if (failed == 0)
            {
                // The folder becomes this window's autosave folder, so the tabs are kept from the start. Their
                // files are already there.
                auto root = SessionsFolder();
                if (!root.empty() && MoveFileExW(folder.c_str(), LiveFolder(root, m_sessionId).c_str(), 0))
                {
                    for (auto const& [doc, name] : restored)
                    {
                        doc->AutosaveFile = name;
                        doc->AutosavedChange = doc->ChangeCount;
                        doc->AutosavedSettings = doc->Settings;
                        doc->AutosavedLanguage = doc->Language;
                    }
                }
                else
                {
                    RemoveFolder(folder);
                }
            }
            else
            {
                // Kept, rather than lose what couldn't be read (from a version of RadPad that writes tabs
                // differently, say).
                auto kept = folder.substr(0, folder.find(RestoringSuffix)) + L".failed";
                RemoveFolder(kept);
                if (MoveFileExW(folder.c_str(), kept.c_str(), 0))
                {
                    folder = kept;
                }
                ShowMessageAsync(hstring{ AppName }, hstring{ std::format(L"{} of the tabs from the last time RadPad was open couldn't be restored. They're kept in {}.", failed, folder) });
            }
        }

        // From now on, keep a copy of the tabs.
        m_autosaveTimer = DispatcherQueue().CreateTimer();
        m_autosaveTimer.Interval(AutosaveInterval);
        m_autosaveTimer.Tick([this](auto&&, auto&&) { Autosave(); });
        m_autosaveTimer.Start();
        Autosave();
    }

    bool MainWindow::Autosave()
    {
        if (m_closed || m_sessionEnded)
        {
            return true;
        }
        auto root = SessionsFolder();
        if (root.empty() || m_sessionId.empty())
        {
            return false;
        }
        auto folder = LiveFolder(root, m_sessionId);
        // Should the folder have gone (it couldn't be moved back after a shutdown was cancelled, say), it's made
        // again with every tab, not just those that have changed.
        if (!FolderExists(folder))
        {
            for (auto const& doc : m_documents)
            {
                doc->AutosavedChange.reset();
            }
            m_autosavedIni.clear();
        }

        // The tabs in the order shown, but not blank new ones. Each is written only when it's changed since it
        // was last written, to a temporary file that then replaces it.
        std::vector<std::tuple<wchar_t const*, std::wstring, std::wstring>> entries;
        std::vector<std::wstring> files;
        int selected = 0;
        auto current = CurrentDocument();
        for (auto const& item : Tabs().TabItems())
        {
            auto doc = FindDocument(item);
            if (!doc || (doc->Path.empty() && doc->Url.empty() && !doc->IsDirty))
            {
                continue;
            }
            if (doc->AutosaveFile.empty())
            {
                doc->AutosaveFile = NewGuidString() + L".tab";
            }
            bool changed = doc->AutosavedChange != doc->ChangeCount || !(doc->AutosavedSettings == doc->Settings) || doc->AutosavedLanguage != doc->Language;
            if (changed)
            {
                CreateDirectoryW(folder.c_str(), nullptr);
                auto path = folder + L"\\" + doc->AutosaveFile;
                auto temporary = path + L".tmp";
                if (!WriteTabFile(temporary, doc, RECT{}) || !MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
                {
                    DeleteFileW(temporary.c_str());
                    return false;
                }
                doc->AutosavedChange = doc->ChangeCount;
                doc->AutosavedSettings = doc->Settings;
                doc->AutosavedLanguage = doc->Language;
            }
            if (doc == current)
            {
                selected = static_cast<int>(files.size());
            }
            entries.emplace_back(L"Session", std::format(L"Tab{}", files.size()), doc->AutosaveFile);
            files.push_back(doc->AutosaveFile);
        }
        if (files.empty())
        {
            RemoveFolder(folder);
            m_autosavedIni.clear();
            return true;
        }

        // session.ini, when anything in it has changed: the tabs, which is selected, and the window.
        WINDOWPLACEMENT placement{ sizeof(placement) };
        GetWindowPlacement(WindowHandle(), &placement);
        auto const& bounds = placement.rcNormalPosition;
        HWND hwnd = WindowHandle();
        entries.emplace_back(L"Session", L"Tabs", std::to_wstring(files.size()));
        entries.emplace_back(L"Session", L"Selected", std::to_wstring(selected));
        entries.emplace_back(L"Window", L"Left", std::to_wstring(bounds.left));
        entries.emplace_back(L"Window", L"Top", std::to_wstring(bounds.top));
        entries.emplace_back(L"Window", L"Right", std::to_wstring(bounds.right));
        entries.emplace_back(L"Window", L"Bottom", std::to_wstring(bounds.bottom));
        // Maximized also for a minimized window that comes back maximized.
        entries.emplace_back(L"Window", L"Maximized", IsZoomed(hwnd) || (IsIconic(hwnd) && (placement.flags & WPF_RESTORETOMAXIMIZED)) ? L"1" : L"0");
        entries.emplace_back(L"Window", L"Minimized", IsIconic(hwnd) ? L"1" : L"0");
        if (m_desktopId != GUID{})
        {
            // As last noted: asking during WM_QUERYENDSESSION would fail (see NoteDesktop).
            entries.emplace_back(L"Window", L"Desktop", GuidString(m_desktopId));
        }
        std::wstring ini;
        for (auto const& [section, key, value] : entries)
        {
            ini += std::format(L"{}:{}={}\n", section, key, value);
        }
        if (ini == m_autosavedIni)
        {
            return true;
        }
        CreateDirectoryW(folder.c_str(), nullptr);
        if (!WriteIniFile(folder + L"\\" + SessionFile, entries))
        {
            return false;
        }
        m_autosavedIni = ini;

        // Files of tabs that have gone (closed, emptied, or moved to another window).
        std::error_code error;
        for (auto const& entry : std::filesystem::directory_iterator(folder, error))
        {
            auto name = entry.path().filename().wstring();
            if (name != SessionFile && std::find(files.begin(), files.end(), name) == files.end())
            {
                DeleteFileW(entry.path().c_str());
            }
        }
        return true;
    }

    void MainWindow::EndAutosave()
    {
        // The window closed normally, after asking about unsaved changes: nothing to keep.
        if (m_autosaveTimer)
        {
            m_autosaveTimer.Stop();
        }
        auto root = SessionsFolder();
        if (!root.empty() && !m_sessionId.empty())
        {
            RemoveFolder(LiveFolder(root, m_sessionId));
        }
    }

    bool MainWindow::EndSession()
    {
        // Windows is ending the session. Bring the copy up to date and hand it over: Sessions\<id> is what
        // "RadPad.exe /restore <id>" restores.
        bool saved = Autosave();
        m_sessionEnded = true;
        auto root = SessionsFolder();
        if (root.empty())
        {
            return false;
        }
        auto ended = root + L"\\" + m_sessionId;
        RemoveFolder(ended);
        auto live = LiveFolder(root, m_sessionId);
        if (FolderExists(live) && !MoveFileExW(live.c_str(), ended.c_str(), 0))
        {
            return false;
        }
        return saved;
    }

    void MainWindow::ResumeSession()
    {
        // The session didn't end after all (another program stopped it): carry on autosaving where it was.
        auto root = SessionsFolder();
        if (!root.empty())
        {
            MoveFileExW((root + L"\\" + m_sessionId).c_str(), LiveFolder(root, m_sessionId).c_str(), 0);
        }
        m_sessionEnded = false;
    }

    void MainWindow::NoteDesktop()
    {
        // The virtual desktop the window is on, for session.ini. It can't ask while handling WM_QUERYENDSESSION:
        // Windows sends that from another process, and while handling such a message COM won't call out to
        // another process (RPC_E_CANTCALLOUT_ININPUTSYNCCALL), as asking Explorer about desktops does. So it's
        // noted beforehand, when the window is activated and once a second (a window can be moved to another
        // desktop without being activated).
        try
        {
            if (!m_desktops)
            {
                m_desktops = create_instance<IVirtualDesktopManager>(CLSID_VirtualDesktopManager);
            }
            GUID desktop{};
            if (SUCCEEDED(m_desktops->GetWindowDesktopId(WindowHandle(), &desktop)) && desktop != GUID{})
            {
                m_desktopId = desktop;
            }
        }
        catch (hresult_error const&)
        {
            m_desktops = nullptr; // Explorer restarted, say; try again next time
        }
    }

    void MainWindow::MoveToSavedDesktop(std::wstring const& ini)
    {
        // Back to the virtual desktop the window was on, if it still exists (Windows 11 keeps desktops, and
        // their ids, across restarts). Otherwise it stays on the current one.
        wchar_t text[40]{};
        GetPrivateProfileStringW(L"Window", L"Desktop", L"", text, ARRAYSIZE(text), ini.c_str());
        GUID desktop{};
        if (!*text || FAILED(IIDFromString(text, &desktop)))
        {
            return;
        }
        try
        {
            auto desktops = create_instance<IVirtualDesktopManager>(CLSID_VirtualDesktopManager);
            if (SUCCEEDED(desktops->MoveWindowToDesktop(WindowHandle(), desktop)))
            {
                m_desktopId = desktop;
            }
        }
        catch (hresult_error const&)
        {
        }
    }

    LRESULT CALLBACK MainWindow::SessionWindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR refData)
    {
        auto self = reinterpret_cast<MainWindow*>(refData);
        if (message == WM_QUERYENDSESSION)
        {
            // Windows asks whether the session may end. Save the tabs now, while there's time; if that fails
            // and there are unsaved changes, say no, so they aren't lost.
            if (self->EndSession() || std::none_of(self->m_documents.begin(), self->m_documents.end(), [](auto const& d) { return d->IsDirty; }))
            {
                return TRUE;
            }
            self->ResumeSession();
            ShutdownBlockReasonCreate(hwnd, L"RadPad couldn't save the unsaved changes so they can be restored.");
            return FALSE;
        }
        if (message == WM_ENDSESSION)
        {
            ShutdownBlockReasonDestroy(hwnd);
            if (wParam)
            {
                // Ending. Save the settings, and go: Windows ends the process once this returns, and when
                // Restart Manager closes RadPad for an installer, RadPad is expected to exit by itself.
                self->SaveSettings();
                TerminateProcess(GetCurrentProcess(), 0);
            }
            self->ResumeSession();
            return 0;
        }
        return DefSubclassProc(hwnd, message, wParam, lParam);
    }
}
