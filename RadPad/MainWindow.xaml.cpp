#include "pch.h"
#include "MainWindow.xaml.h"
#if __has_include("MainWindow.g.cpp")
#include "MainWindow.g.cpp"
#endif
#include "MainWindowHelpers.h"

// The main window: start-up, keyboard handling, closing, the title and status bar, editor settings, zoom,
// drag and drop, and saving settings. The rest of MainWindow is in MainWindow.<area>.cpp, one file per area.
namespace winrt::RadPad::implementation
{
    void MainWindow::InitializeComponent()
    {
        MainWindowT::InitializeComponent();

        // Draw the tab strip in the title bar; only the empty area after the tabs drags the window.
        ExtendsContentIntoTitleBar(true);
        SetTitleBar(TitleBarDragRegion());
        if (instance::IsElevated())
        {
            ElevatedBadge().Visibility(Visibility::Visible);
        }

        auto appWindow = AppWindow();
        auto titleBar = appWindow.TitleBar();
        titleBar.ButtonBackgroundColor(Colors::Transparent());
        titleBar.ButtonInactiveBackgroundColor(Colors::Transparent());

        UINT dpi = GetDpiForWindow(WindowHandle());

        // The app icon from RadPad.rc, for Alt+Tab and the taskbar. The small icon is loaded separately
        // so the 16-24 px artwork is used rather than a shrunken large icon.
        auto loadIcon = [dpi](int metric)
        {
            int size = GetSystemMetricsForDpi(metric, dpi);
            return static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, size, size, LR_SHARED));
        };
        if (auto icon = loadIcon(SM_CXICON))
        {
            appWindow.SetIcon(GetIconIdFromIcon(icon));
        }
        if (auto smallIcon = loadIcon(SM_CXSMICON))
        {
            SendMessageW(WindowHandle(), WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(smallIcon));
        }

        appWindow.Resize({ MulDiv(1100, dpi, 96), MulDiv(760, dpi, 96) });
        StartSession(); // may move the window to where a restored session's was

        instance::SetTaskbarRelaunch(WindowHandle());

        // Files opened from the command line (e.g. the jump list or Explorer) while this window is open.
        instance::AcceptForwardedFiles(WindowHandle(), [this](std::vector<std::wstring> const& files)
        {
            for (auto const& file : files)
            {
                OpenFile(file);
            }
        });

        appWindow.Closing([this](auto&&, AppWindowClosingEventArgs const& args) { OnAppWindowClosing(args); });
        Closed([this](auto&&, auto&&)
        {
            m_closed = true;
            RemoveWindowSubclass(WindowHandle(), SessionWindowProc, 2);
            EndAutosave();
            SaveSettings();
        });
        // Pick up files removed from the taskbar jump list. Closing the jump list can reactivate the window
        // before Windows has saved the removal, so activation checks again a moment later, and the menu
        // also checks just before it opens.
        // Pick up changes made by other programs to open files.
        m_fileWatchTimer = DispatcherQueue().CreateTimer();
        m_fileWatchTimer.Interval(std::chrono::seconds(1));
        m_fileWatchTimer.Tick([this](auto&&, auto&&)
        {
            CheckFilesOnDisk();
            NoteDesktop(); // for saving the session
        });
        m_fileWatchTimer.Start();

        m_jumpListSyncTimer = DispatcherQueue().CreateTimer();
        m_jumpListSyncTimer.Interval(std::chrono::milliseconds(1500));
        m_jumpListSyncTimer.IsRepeating(false);
        m_jumpListSyncTimer.Tick([this](auto&&, auto&&) { SyncWithJumpList(); });
        Activated([this](auto&&, WindowActivatedEventArgs const& args)
        {
            NoteDesktop();
            if (m_loaded && args.WindowActivationState() != WindowActivationState::Deactivated)
            {
                SyncWithJumpList();
                m_jumpListSyncTimer.Start();
            }
            if (args.WindowActivationState() == WindowActivationState::Deactivated)
            {
                EndTabCycle(); // Ctrl may be released in another window
            }
        });
        RecentFilesMenu().PointerEntered([this](auto&&, auto&&) { SyncWithJumpList(); });
        RecentFilesMenu().GotFocus([this](auto&&, auto&&) { SyncWithJumpList(); });

        LoadSettings();
        UpdateFontMetrics();
        OnRecentFilesChanged();
        StatusBarItem().IsChecked(m_statusBarVisible);
        InvisibleCharactersItem().IsChecked(m_showInvisibleCharacters);
        StatusBar().Visibility(m_statusBarVisible ? Visibility::Visible : Visibility::Collapsed);
        MatchCaseCheck().IsChecked(m_findMatchCase);
        WholeWordCheck().IsChecked(m_findWholeWord);
        RegexCheck().IsChecked(m_findRegex);
        WrapAroundCheck().IsChecked(m_findWrapAround);
        IncrementalCheck().IsChecked(m_findIncremental);
        HighlightAllCheck().IsChecked(m_findHighlightAll);
        ShowOutputPanel(m_outputPanelVisible);
        // The bar above the output panel and the panel's heading resize it: they show the up-down pointer
        // (ProtectedCursor is only reachable through this interface) and highlight the bar under the pointer.
        for (UIElement handle : { OutputSplitter().as<UIElement>(), OutputHeader().as<UIElement>() })
        {
            handle.as<IUIElementProtected>().ProtectedCursor(Microsoft::UI::Input::InputSystemCursor::Create(Microsoft::UI::Input::InputSystemCursorShape::SizeNorthSouth));
            handle.PointerEntered([this](auto&&, auto&&) { HighlightOutputSplitter(true); });
            handle.PointerExited([this](auto&&, auto&&) { HighlightOutputSplitter(false); });
        }
        // The output box selects a word on double-click and ignores Enter as it's read-only, marking both
        // handled, so these handlers ask to see handled events too.
        OutputBox().AddHandler(UIElement::DoubleTappedEvent(), box_value(DoubleTappedEventHandler([this](auto&&, DoubleTappedRoutedEventArgs const& e)
        {
            e.Handled(OpenOutputLocationAtCaret());
        })), true);
        OutputBox().AddHandler(UIElement::KeyDownEvent(), box_value(KeyEventHandler([this](auto&&, KeyRoutedEventArgs const& e)
        {
            if (e.Key() == Windows::System::VirtualKey::Enter)
            {
                e.Handled(OpenOutputLocationAtCaret());
            }
        })), true);
        // Its scroll bars only exist once it's shown, which resizes it.
        OutputBox().SizeChanged([](IInspectable const& sender, auto&&) { UseArrowOverScrollBars(sender.as<DependencyObject>()); });
        AddZoomAccelerators();
        for (auto const& menu : MainMenu().Items())
        {
            AddMenuAccessKeys(menu.Items());
            // Escape closes an open menu and leaves focus on its title in the menu bar; Escape there goes back
            // to where focus was before the menu, as in Win32 menus. Not when the title isn't what has focus:
            // then the key is closing the menu.
            menu.AddHandler(UIElement::KeyDownEvent(), box_value(KeyEventHandler([this](IInspectable const& sender, KeyRoutedEventArgs const& e)
            {
                if (e.Key() == VirtualKey::Escape && !IsKeyDown(VK_CONTROL) && !IsKeyDown(VK_MENU) && !IsKeyDown(VK_SHIFT)
                    && e.OriginalSource().as<Windows::Foundation::IUnknown>() == sender.as<Windows::Foundation::IUnknown>())
                {
                    LeaveMenuBar();
                    e.Handled(true);
                }
            })), true);
        }
        // Where focus was outside the menu bar, for Escape to go back to. Menus' items are in popups, outside RootGrid.
        RootGrid().GotFocus([this](auto&&, RoutedEventArgs const& e)
        {
            if (auto element = e.OriginalSource().try_as<UIElement>(); element && !IsInMenuBar(element))
            {
                m_focusBeforeMenu = make_weak(element);
            }
        });
        m_languageErrors = syntax::LoadLanguages(LanguageFolders());
        BuildLanguageMenus();
        m_themeErrors = themes::LoadThemes(ThemeFolders());
        ReloadTools();
        BuildColorThemeMenu();
        ApplyColorTheme();
        BuildIndentMenus();
        UpdateWhitespaceAvailability();

        // A colour theme can have different colours for the app's light and dark modes.
        RootGrid().ActualThemeChanged([this](auto&&, auto&&) { ApplyColorTheme(); });

        // handledEventsToo: the editor handles drag events itself, but we still want file drops anywhere.
        RootGrid().AddHandler(UIElement::DragOverEvent(), box_value(DragEventHandler{ this, &MainWindow::OnDragOver }), true);
        RootGrid().AddHandler(UIElement::DropEvent(), box_value(DragEventHandler{ [this](IInspectable const&, DragEventArgs const& e) { OnDropAsync(e); } }), true);
    }

    HWND MainWindow::WindowHandle()
    {
        HWND hwnd{};
        check_hresult(m_inner.as<::IWindowNative>()->get_WindowHandle(&hwnd));
        return hwnd;
    }

    void MainWindow::RootGrid_Loaded(IInspectable const&, RoutedEventArgs const&)
    {
        if (m_loaded)
        {
            return;
        }
        m_loaded = true;

        // The tabs of a saved session, if StartSession claimed one; then autosaving starts.
        RestoreSessionTabs();

        // Open any files passed on the command line, e.g. "RadPad.exe a.txt b.txt", or a tab dragged out of
        // another RadPad window ("RadPad.exe /tab <file>"). "/restore <id>" was handled by StartSession.
        int argc = 0;
        if (auto argv = CommandLineToArgvW(GetCommandLineW(), &argc))
        {
            if (argc == 3 && _wcsicmp(argv[1], instance::TabArgument) == 0)
            {
                OpenStartupTab(argv[2]);
            }
            else if (argc > 1 && _wcsicmp(argv[1], instance::RestoreArgument) == 0)
            {
            }
            else
            {
                for (int i = 1; i < argc; ++i)
                {
                    OpenFile(argv[i]);
                }
            }
            LocalFree(argv);
        }

        if (m_documents.empty())
        {
            CreateDocument();
        }
        if (!m_languageErrors.empty() || !m_themeErrors.empty() || !m_toolErrors.empty())
        {
            ShowLoadErrors();
        }
    }

    void MainWindow::RootGrid_PreviewKeyDown(IInspectable const&, KeyRoutedEventArgs const& e)
    {
        auto key = e.Key();
        bool ctrl = IsKeyDown(VK_CONTROL);
        bool shift = IsKeyDown(VK_SHIFT);
        bool alt = IsKeyDown(VK_MENU);

        if (key == VirtualKey::Escape && !ctrl && !alt && FindPanel().Visibility() == Visibility::Visible)
        {
            HideFindPanel();
            e.Handled(true);
            return;
        }

        // F8 shows or hides the output panel (View > Output panel).
        if (key == VirtualKey::F8 && !ctrl && !alt && !shift)
        {
            ShowOutputPanel(!m_outputPanelVisible);
            e.Handled(true);
            return;
        }

        if (!ctrl || alt)
        {
            return;
        }

        if (key == VirtualKey::Tab)
        {
            CycleRecentTabs(shift);
            e.Handled(true);
        }
        else if ((key == VirtualKey::W || key == VirtualKey::F4) && !shift)
        {
            if (auto doc = CurrentDocument())
            {
                CloseDocumentAsync(doc);
            }
            e.Handled(true);
        }
        else if (key >= VirtualKey::Number1 && key <= VirtualKey::Number9 && !shift)
        {
            // Ctrl+1..8 select that tab, Ctrl+9 selects the last tab.
            int index = static_cast<int>(key) - static_cast<int>(VirtualKey::Number1);
            SelectTabAt(key == VirtualKey::Number9 ? static_cast<int>(m_documents.size()) - 1 : index);
            e.Handled(true);
        }
    }

    void MainWindow::RootGrid_PreviewKeyUp(IInspectable const&, KeyRoutedEventArgs const& e)
    {
        auto key = e.Key();
        if (key == VirtualKey::Control || key == VirtualKey::LeftControl || key == VirtualKey::RightControl)
        {
            EndTabCycle();
        }
    }

    void MainWindow::OnAppWindowClosing(AppWindowClosingEventArgs const& args)
    {
        if (m_forceClose || std::none_of(m_documents.begin(), m_documents.end(), [](auto const& d) { return d->IsDirty; }))
        {
            return;
        }
        args.Cancel(true);
        TryCloseWindowAsync();
    }

    fire_and_forget MainWindow::TryCloseWindowAsync()
    {
        if (m_closePending)
        {
            co_return;
        }

        auto strong = get_strong();
        m_closePending = true;
        auto documents = m_documents;
        for (auto const& doc : documents)
        {
            if (!co_await ConfirmCloseDocumentAsync(doc))
            {
                m_closePending = false;
                co_return;
            }
        }
        m_forceClose = true;
        Close();
    }

    void MainWindow::UpdateDocumentState(std::shared_ptr<Document> const& doc)
    {
        ++doc->ChangeCount; // for autosaving
        doc->IsDirty = doc->DeletedOnDisk || EditorText(doc->Editor) != doc->SavedText || doc->Encoding != doc->SavedEncoding || doc->Eol != doc->SavedEol;

        // Unsaved changes show as a dot in place of the tab's close button (UpdateCloseButton), and in the tooltip.
        auto name = doc->DisplayName();
        auto state = doc->DeletedOnDisk ? L"Moved or deleted by another program" : doc->IsDirty ? L"Unsaved changes" : L"";
        auto header = name + L"\n" + state; // what's shown, to tell when it changes
        if (header != doc->Header)
        {
            doc->Header = header;
            doc->Tab.Header(box_value(hstring{ name }));
            std::wstring where = !doc->Path.empty() ? doc->Path : !doc->Url.empty() ? doc->Url : name;
            ToolTipService::SetToolTip(doc->Tab, box_value(hstring{ *state ? where + L"\n" + state : where }));
            Automation::AutomationProperties::SetName(doc->Tab, hstring{ *state ? name + L", " + state : name });
            UpdateCloseButton(doc);
            if (doc == CurrentDocument())
            {
                UpdateTitle();
            }
        }
    }

    void MainWindow::UpdateCloseButton(std::shared_ptr<Document> const& doc)
    {
        // A dot while the tab has unsaved changes, as in other editors, turning back into the cross while the mouse
        // is over it so it's clear it still closes the tab. The dot is smaller than the cross's glyph size, as a full
        // circle at that size looks much heavier than the thin cross.
        if (!doc->CloseButton)
        {
            return; // not shown yet: done once the tab is loaded (CreateDocument)
        }
        if (doc->IsDirty && !doc->CloseButtonHovered)
        {
            FontIcon dot;
            dot.Glyph(L"\xE91F");
            dot.FontSize(8);
            doc->CloseButton.Content(dot);
        }
        else
        {
            doc->CloseButton.Content(box_value(L"\xE711")); // the template's cross
        }
    }

    void MainWindow::UpdateTitle()
    {
        std::wstring title{ AppName };
        if (auto doc = CurrentDocument())
        {
            title = (doc->IsDirty ? L"*" : L"") + doc->DisplayName() + L" - " + title;
        }
        // As Command Prompt and Terminal do, so the taskbar and Alt+Tab tell an elevated window apart.
        if (instance::IsElevated())
        {
            title = L"Administrator: " + title;
        }
        Title(title);
    }

    void MainWindow::UpdateStatusBar()
    {
        auto doc = CurrentDocument();
        if (!doc)
        {
            return;
        }

        // The tab's own settings.
        ZoomText().Text(std::format(L"{}%", doc->Settings.Zoom));
        WordWrapItem().IsChecked(doc->Settings.WordWrap);
        ShowWhitespaceItem().IsChecked(doc->Settings.ShowWhitespace);
        TrailingWhitespaceItem().IsChecked(doc->Settings.HighlightTrailingWhitespace);
        RainbowBracketsItem().IsChecked(doc->Settings.RainbowBrackets);
        UpdateIndentUI();

        // A file with mixed line endings shows which one saving will use for them all.
        LineEndingButton().Content(box_value(hstring{ (doc->MixedEol ? L"Mixed → " : L"") + std::wstring{ textfile::LineEndingName(doc->Eol) } }));
        EncodingButton().Content(box_value(hstring{ textfile::EncodingName(doc->Encoding) }));
        LanguageButton().Content(box_value(hstring{ syntax::LanguageName(doc->Language) }));
        CrlfItem().IsChecked(doc->Eol == LineEnding::CRLF);
        LfItem().IsChecked(doc->Eol == LineEnding::LF);
        CrItem().IsChecked(doc->Eol == LineEnding::CR);
        Utf8Item().IsChecked(doc->Encoding == TextEncoding::Utf8);
        Utf8BomItem().IsChecked(doc->Encoding == TextEncoding::Utf8Bom);
        Utf16LEItem().IsChecked(doc->Encoding == TextEncoding::Utf16LE);
        Utf16BEItem().IsChecked(doc->Encoding == TextEncoding::Utf16BE);
        AnsiItem().IsChecked(doc->Encoding == TextEncoding::Ansi);
        UpdateReadOnlyItem(doc);
        for (auto const& [item, language] : m_languageItems)
        {
            item.IsChecked(language == doc->Language);
        }
        UpdateCaretPosition();
    }

    void MainWindow::UpdateCaretPosition()
    {
        auto doc = CurrentDocument();
        if (!doc)
        {
            return;
        }

        auto text = EditorText(doc->Editor);
        int caret = SelectionStart(doc->Editor);
        auto [line, column] = LineColumnAt(text, caret);
        // Names a character after the caret that can't be seen, so it can be told apart from others like it.
        auto invisible = caret >= 0 && caret < static_cast<int>(text.size()) ? InvisibleCharacterName(text[caret]) : std::wstring_view{};
        CaretPositionText().Text(invisible.empty()
            ? std::format(L"Ln {}, Col {}", line, column)
            : std::format(L"Ln {}, Col {} \x00B7 U+{:04X} {}", line, column, static_cast<unsigned>(text[caret]), invisible));

        // A selection can include the final paragraph mark, which isn't part of the text.
        size_t selected = std::min(static_cast<size_t>(std::max(SelectionLength(doc->Editor), 0)), text.size());
        CharacterCountText().Text(selected > 0
            ? std::format(L"{} of {} characters", selected, text.size())
            : std::format(L"{} characters", text.size()));
    }

    void MainWindow::ApplyFont(ITextCharacterFormat const& format, int zoom)
    {
        // Bold and italic are left to the control's FontWeight and FontStyle: setting them on a range
        // takes RichEdit around 70µs per character, against milliseconds for the control properties.
        format.Name(m_fontFamily);
        format.Size(static_cast<float>(m_fontPoints * zoom / 100.0));
    }

    void MainWindow::ApplyEditorSettings(std::shared_ptr<Document> const& doc)
    {
        auto editor = doc->Editor;
        auto const& settings = doc->Settings;
        editor.FontFamily(Media::FontFamily{ m_fontFamily });
        editor.FontSize(m_fontPoints * 96.0 / 72.0 * settings.Zoom / 100.0);
        editor.FontWeight(m_fontBold ? Microsoft::UI::Text::FontWeights::Bold() : Microsoft::UI::Text::FontWeights::Normal());
        editor.FontStyle(m_fontItalic ? Windows::UI::Text::FontStyle::Italic : Windows::UI::Text::FontStyle::Normal);
        editor.TextWrapping(settings.WordWrap ? TextWrapping::Wrap : TextWrapping::NoWrap);
        // A dark colour theme with the app in light mode, or the other way round, brings its own background;
        // match the editor to it so the caret, selection and scrollbars stay visible.
        bool appIsDark = IsDarkTheme();
        editor.RequestedTheme(m_palette.Dark == appIsDark ? ElementTheme::Default : m_palette.Dark ? ElementTheme::Dark : ElementTheme::Light);
        // With word wrap, room on the right for the wrap markers (see DrawWrapMarkers).
        editor.Padding(Thickness{ EditorPadding, 8, EditorPadding + (settings.WordWrap ? WrapMarkerWidth : 0), 8 });

        // Set the font name and size on the existing text and on the default format for new text too,
        // since text that has been coloured carries its own character formatting.
        auto document = editor.Document();
        FormattingScope scope{ editor };
        auto defaultFormat = document.GetDefaultCharacterFormat();
        ApplyFont(defaultFormat, settings.Zoom);
        defaultFormat.ForegroundColor(TokenColor(TokenKind::Plain));
        document.SetDefaultCharacterFormat(defaultFormat);
        // Tab stops every TabWidth spaces, in points (the font size is in points too). RichEditBox
        // paragraphs also carry an explicit stop at half an inch, which would come first, so clear it.
        // The stop is kept in twips (1/20 point), so it's rounded down, to just short of TabWidth characters.
        // Rounded up (or exact), a word TabWidth characters long would end just before the stop, and the tab
        // after it would only move to there: no space at all. Just short, the tab goes on to the next stop.
        double tabStopTwips = settings.TabWidth * m_spaceAdvance * m_fontPoints * settings.Zoom / 100.0 * 20;
        document.DefaultTabStop(static_cast<float>(std::max(std::ceil(tabStopTwips) - 1, 1.0) / 20));
        auto defaultParagraph = document.GetDefaultParagraphFormat();
        defaultParagraph.ClearAllTabs();
        document.SetDefaultParagraphFormat(defaultParagraph);
        document.GetRange(0, static_cast<int>(EditorText(editor).size()) + 1).ParagraphFormat().ClearAllTabs();
        ApplyFont(document.GetRange(0, static_cast<int>(EditorText(editor).size()) + 1).CharacterFormat(), settings.Zoom);
        ScheduleRepaint(doc); // a font or zoom change can bring more text into view
    }

    void MainWindow::ApplyEditorSettingsToAll()
    {
        for (auto const& doc : m_documents)
        {
            ApplyEditorSettings(doc);
        }
    }

    bool MainWindow::IsDarkTheme()
    {
        return RootGrid().ActualTheme() == ElementTheme::Dark;
    }

    void MainWindow::SetZoom(int zoom)
    {
        // The current tab's zoom; the others keep theirs.
        auto doc = CurrentDocument();
        if (!doc)
        {
            return;
        }
        doc->Settings.Zoom = std::clamp(zoom, MinZoom, MaxZoom);
        ApplyEditorSettings(doc);
        ZoomText().Text(std::format(L"{}%", doc->Settings.Zoom));
        UpdateEditorOverlay();
    }

    void MainWindow::ZoomBy(int step)
    {
        if (auto doc = CurrentDocument())
        {
            SetZoom(doc->Settings.Zoom + step);
        }
    }

    void MainWindow::AddZoomAccelerators()
    {
        auto add = [](MenuFlyoutItem const& item, VirtualKey key)
        {
            KeyboardAccelerator accelerator;
            accelerator.Key(key);
            accelerator.Modifiers(VirtualKeyModifiers::Control);
            item.KeyboardAccelerators().Append(accelerator);
        };
        add(ZoomInItem(), static_cast<VirtualKey>(VK_OEM_PLUS));
        add(ZoomInItem(), VirtualKey::Add);
        add(ZoomOutItem(), static_cast<VirtualKey>(VK_OEM_MINUS));
        add(ZoomOutItem(), VirtualKey::Subtract);
        add(ZoomResetItem(), VirtualKey::Number0);
        add(ZoomResetItem(), VirtualKey::NumberPad0);
    }

    // Typing an item's access key in an open menu chooses it, as in Win32 menus. WinUI's key tips only do this
    // when Alt is pressed and released before the menu's letter; Alt+F pressed together opens the menu without them.
    void MainWindow::AddMenuAccessKeys(Windows::Foundation::Collections::IVector<MenuFlyoutItemBase> const& items)
    {
        for (auto const& item : items)
        {
            item.AccessKeyInvoked([this](UIElement const& sender, auto&&) { m_menuAccessKeyItem = sender.as<MenuFlyoutItemBase>(); });
            item.AddHandler(UIElement::KeyDownEvent(), box_value(KeyEventHandler([this, items](IInspectable const& sender, KeyRoutedEventArgs const& e)
            {
                OnMenuKeyDown(items, sender, e);
            })), true);
            if (auto subMenu = item.try_as<MenuFlyoutSubItem>())
            {
                AddMenuAccessKeys(subMenu.Items());
            }
        }
    }

    void MainWindow::OnMenuKeyDown(Windows::Foundation::Collections::IVector<MenuFlyoutItemBase> const& items, IInspectable const& sender, KeyRoutedEventArgs const& e)
    {
        // Only for the focused item, not for the item of a submenu the key press is passing through.
        if (e.OriginalSource().as<Windows::Foundation::IUnknown>() != sender.as<Windows::Foundation::IUnknown>() || IsKeyDown(VK_CONTROL) || IsKeyDown(VK_MENU))
        {
            return;
        }
        auto key = static_cast<int>(e.Key());
        if (!((key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9')))
        {
            return;
        }
        MenuFlyoutItemBase target{ nullptr };
        for (auto const& item : items)
        {
            auto accessKey = item.AccessKey();
            if (accessKey.size() == 1 && towupper(accessKey[0]) == static_cast<wchar_t>(key) && item.IsEnabled() && item.Visibility() == Visibility::Visible)
            {
                target = item;
                break;
            }
        }
        if (!target)
        {
            return;
        }
        e.Handled(true);
        // If WinUI's key tips are showing they choose the item themselves, before or after this key event.
        if (m_menuAccessKeyItem == target)
        {
            m_menuAccessKeyItem = nullptr;
            return;
        }
        DispatcherQueue().TryEnqueue(Microsoft::UI::Dispatching::DispatcherQueuePriority::Low, [this, target]()
        {
            if (m_menuAccessKeyItem == target)
            {
                m_menuAccessKeyItem = nullptr;
                return;
            }
            ChooseMenuItem(target);
        });
    }

    bool MainWindow::IsInMenuBar(DependencyObject element)
    {
        auto menuBar = MainMenu().as<DependencyObject>();
        for (; element; element = VisualTreeHelper::GetParent(element))
        {
            if (element == menuBar)
            {
                return true;
            }
        }
        return false;
    }

    void MainWindow::LeaveMenuBar()
    {
        auto element = m_focusBeforeMenu.get();
        if (element && element.XamlRoot() && !IsInMenuBar(element) && element.Focus(FocusState::Keyboard))
        {
            return;
        }
        FocusEditor(CurrentDocument());
    }

    void MainWindow::ChooseMenuItem(MenuFlyoutItemBase const& item)
    {
        namespace Peers = Microsoft::UI::Xaml::Automation::Peers;
        if (auto subMenu = item.try_as<MenuFlyoutSubItem>())
        {
            // Open the submenu and move to its first item, as the Right key does.
            subMenu.Focus(FocusState::Keyboard);
            if (auto peer = Peers::FrameworkElementAutomationPeer::CreatePeerForElement(subMenu))
            {
                if (auto expander = peer.GetPattern(Peers::PatternInterface::ExpandCollapse).try_as<Microsoft::UI::Xaml::Automation::Provider::IExpandCollapseProvider>())
                {
                    expander.Expand();
                }
            }
            DispatcherQueue().TryEnqueue(Microsoft::UI::Dispatching::DispatcherQueuePriority::Low, [subMenu]()
            {
                for (auto const& child : subMenu.Items())
                {
                    if (!child.try_as<MenuFlyoutSeparator>() && child.IsEnabled() && child.Visibility() == Visibility::Visible)
                    {
                        child.Focus(FocusState::Keyboard);
                        break;
                    }
                }
            });
        }
        else if (auto menuItem = item.try_as<MenuFlyoutItem>())
        {
            // As Enter does: toggles a toggle item, raises Click and closes the menu.
            Peers::MenuFlyoutItemAutomationPeer(menuItem).Invoke();
        }
    }

    void MainWindow::OnDragOver(IInspectable const&, DragEventArgs const& e)
    {
        // A link (from a browser, say) is opened unless the editor has taken it as text to insert.
        bool link = e.DataView().Contains(StandardDataFormats::WebLink()) && !e.Handled();
        if (e.DataView().Contains(StandardDataFormats::StorageItems()) || link)
        {
            e.AcceptedOperation(DataPackageOperation::Copy);
            e.DragUIOverride().Caption(L"Open");
        }
    }

    fire_and_forget MainWindow::OnDropAsync(DragEventArgs e)
    {
        auto strong = get_strong();
        if (e.DataView().Contains(StandardDataFormats::WebLink()) && !e.Handled())
        {
            auto deferral = e.GetDeferral();
            Uri link{ nullptr };
            try
            {
                link = co_await e.DataView().GetWebLinkAsync();
            }
            catch (hresult_error const&)
            {
            }
            deferral.Complete();
            if (link && instance::IsUrl(link.AbsoluteUri()))
            {
                OpenUrlAsync(std::wstring{ link.AbsoluteUri() });
            }
            co_return;
        }
        if (!e.DataView().Contains(StandardDataFormats::StorageItems()))
        {
            co_return;
        }

        // Items that can't be given as files (from a zip folder or a phone, say) make this throw.
        auto deferral = e.GetDeferral();
        Windows::Foundation::Collections::IVectorView<IStorageItem> items{ nullptr };
        try
        {
            items = co_await e.DataView().GetStorageItemsAsync();
        }
        catch (hresult_error const&)
        {
        }
        deferral.Complete();
        if (!items)
        {
            co_return;
        }
        for (auto const& item : items)
        {
            // A virtual item has no path.
            if (auto file = item.try_as<StorageFile>(); file && !file.Path().empty())
            {
                OpenFile(std::wstring{ file.Path() });
            }
        }
    }

    void MainWindow::LoadSettings()
    {
        auto path = SettingsFilePath();
        if (path.empty())
        {
            return;
        }

        wchar_t buffer[256]{};
        GetPrivateProfileStringW(L"Editor", L"FontFamily", L"Consolas", buffer, ARRAYSIZE(buffer), path.c_str());
        m_fontFamily = buffer[0] ? buffer : L"Consolas";
        GetPrivateProfileStringW(L"View", L"ColorTheme", themes::DefaultThemeName, buffer, ARRAYSIZE(buffer), path.c_str());
        m_colorTheme = buffer[0] ? buffer : themes::DefaultThemeName;
        GetPrivateProfileStringW(L"Editor", L"FontSize", L"11", buffer, ARRAYSIZE(buffer), path.c_str());
        m_fontPoints = _wtof(buffer);
        if (m_fontPoints < 1 || m_fontPoints > 400)
        {
            m_fontPoints = DefaultFontPoints;
        }
        m_fontBold = GetPrivateProfileIntW(L"Editor", L"Bold", 0, path.c_str()) != 0;
        m_fontItalic = GetPrivateProfileIntW(L"Editor", L"Italic", 0, path.c_str()) != 0;
        // The defaults for new tabs (Format > Default settings).
        m_defaults.WordWrap = GetPrivateProfileIntW(L"Editor", L"WordWrap", 0, path.c_str()) != 0;
        m_defaults.Zoom = std::clamp(static_cast<int>(GetPrivateProfileIntW(L"Editor", L"Zoom", DefaultZoom, path.c_str())), MinZoom, MaxZoom);
        m_defaults.InsertSpaces = GetPrivateProfileIntW(L"Editor", L"InsertSpaces", 0, path.c_str()) != 0;
        m_defaults.IndentSize = std::clamp(static_cast<int>(GetPrivateProfileIntW(L"Editor", L"IndentSize", 4, path.c_str())), 1, 8);
        m_defaults.TabWidth = std::clamp(static_cast<int>(GetPrivateProfileIntW(L"Editor", L"TabWidth", 8, path.c_str())), 1, 8);
        m_defaultEncoding = static_cast<TextEncoding>(std::clamp(static_cast<int>(GetPrivateProfileIntW(L"Editor", L"Encoding", 0, path.c_str())), 0, textfile::EncodingCount - 1));
        m_defaultEol = static_cast<LineEnding>(std::clamp(static_cast<int>(GetPrivateProfileIntW(L"Editor", L"LineEnding", 0, path.c_str())), 0, 2));
        m_statusBarVisible = GetPrivateProfileIntW(L"View", L"StatusBar", 1, path.c_str()) != 0;
        m_defaults.ShowWhitespace = GetPrivateProfileIntW(L"View", L"ShowWhitespace", 0, path.c_str()) != 0;
        m_showInvisibleCharacters = GetPrivateProfileIntW(L"View", L"ShowInvisibleCharacters", 1, path.c_str()) != 0;
        m_defaults.HighlightTrailingWhitespace = GetPrivateProfileIntW(L"View", L"HighlightTrailingWhitespace", 1, path.c_str()) != 0;
        m_defaults.RainbowBrackets = GetPrivateProfileIntW(L"View", L"RainbowBrackets", 1, path.c_str()) != 0;
        m_outputPanelVisible = GetPrivateProfileIntW(L"View", L"OutputPanel", 0, path.c_str()) != 0;
        m_outputPanelHeight = std::clamp(static_cast<int>(GetPrivateProfileIntW(L"View", L"OutputPanelHeight", 200, path.c_str())), 60, 2000);
        m_findMatchCase = GetPrivateProfileIntW(L"Find", L"MatchCase", 0, path.c_str()) != 0;
        m_findWholeWord = GetPrivateProfileIntW(L"Find", L"WholeWord", 0, path.c_str()) != 0;
        m_findRegex = GetPrivateProfileIntW(L"Find", L"RegularExpression", 0, path.c_str()) != 0;
        m_findWrapAround = GetPrivateProfileIntW(L"Find", L"WrapAround", 1, path.c_str()) != 0;
        m_findIncremental = GetPrivateProfileIntW(L"Find", L"Incremental", 0, path.c_str()) != 0;
        m_findHighlightAll = GetPrivateProfileIntW(L"Find", L"HighlightAll", 1, path.c_str()) != 0;

        m_savedSettings.clear();
        for (auto const& setting : SettingsValues())
        {
            m_savedSettings.push_back(setting.Value);
        }
        LoadRecentFiles();
    }

    // The settings SaveSettings writes, in the same order every time.
    std::vector<MainWindow::SettingValue> MainWindow::SettingsValues() const
    {
        auto flag = [](bool value) { return std::wstring{ value ? L"1" : L"0" }; };
        auto number = [](auto value) { return std::to_wstring(static_cast<int>(value)); };
        return {
            { L"Editor", L"FontFamily", m_fontFamily },
            { L"View", L"ColorTheme", m_colorTheme },
            { L"Editor", L"FontSize", std::format(L"{:g}", m_fontPoints) },
            { L"Editor", L"Bold", flag(m_fontBold) },
            { L"Editor", L"Italic", flag(m_fontItalic) },
            { L"Editor", L"WordWrap", flag(m_defaults.WordWrap) },
            { L"Editor", L"Zoom", number(m_defaults.Zoom) },
            { L"Editor", L"InsertSpaces", flag(m_defaults.InsertSpaces) },
            { L"Editor", L"IndentSize", number(m_defaults.IndentSize) },
            { L"Editor", L"TabWidth", number(m_defaults.TabWidth) },
            { L"Editor", L"Encoding", number(m_defaultEncoding) },
            { L"Editor", L"LineEnding", number(m_defaultEol) },
            { L"View", L"StatusBar", flag(m_statusBarVisible) },
            { L"View", L"ShowWhitespace", flag(m_defaults.ShowWhitespace) },
            { L"View", L"ShowInvisibleCharacters", flag(m_showInvisibleCharacters) },
            { L"View", L"HighlightTrailingWhitespace", flag(m_defaults.HighlightTrailingWhitespace) },
            { L"View", L"RainbowBrackets", flag(m_defaults.RainbowBrackets) },
            { L"View", L"OutputPanel", flag(m_outputPanelVisible) },
            { L"View", L"OutputPanelHeight", number(m_outputPanelHeight) },
            { L"Find", L"MatchCase", flag(m_findMatchCase) },
            { L"Find", L"WholeWord", flag(m_findWholeWord) },
            { L"Find", L"RegularExpression", flag(m_findRegex) },
            { L"Find", L"WrapAround", flag(m_findWrapAround) },
            { L"Find", L"Incremental", flag(m_findIncremental) },
            { L"Find", L"HighlightAll", flag(m_findHighlightAll) },
        };
    }

    // The recent files are shared by every RadPad window, in this process or another, so they're read again
    // before each change and saved straight after it, rather than with the other settings, which would write
    // back this window's copy over files other windows have added since.
    void MainWindow::LoadRecentFiles()
    {
        auto path = SettingsFilePath();
        if (path.empty())
        {
            return; // nowhere to keep them, so this window's list is the only one
        }
        m_recentFiles.clear();
        std::wstring file(32768, L'\0'); // long enough for any path
        for (int i = 1; i <= 10; ++i)
        {
            DWORD length = GetPrivateProfileStringW(L"RecentFiles", std::format(L"File{}", i).c_str(), L"", file.data(), static_cast<DWORD>(file.size()), path.c_str());
            if (length > 0)
            {
                m_recentFiles.emplace_back(file.c_str(), length);
            }
        }
    }

    void MainWindow::SaveRecentFiles()
    {
        auto path = SettingsFilePath();
        if (path.empty())
        {
            return;
        }
        WritePrivateProfileStringW(L"RecentFiles", nullptr, nullptr, path.c_str()); // remove the old list
        for (size_t i = 0; i < m_recentFiles.size(); ++i)
        {
            WritePrivateProfileStringW(L"RecentFiles", std::format(L"File{}", i + 1).c_str(), m_recentFiles[i].c_str(), path.c_str());
        }
    }

    void MainWindow::SaveSettings()
    {
        auto path = SettingsFilePath();
        if (path.empty())
        {
            return;
        }

        // Only the settings this window has changed since it read or wrote them. Other RadPad windows share the
        // file, and writing all of them would put back this window's old values over ones another window has
        // changed since (when this window closes, say). This is called as soon as any setting changes, so each
        // change is written, also one that puts back the value this window started with.
        if (m_savedSettings.empty())
        {
            return; // not read yet, so there's nothing to compare with
        }
        auto values = SettingsValues();
        m_savedSettings.resize(values.size());
        for (size_t i = 0; i < values.size(); ++i)
        {
            if (values[i].Value != m_savedSettings[i])
            {
                WritePrivateProfileStringW(values[i].Section, values[i].Key, values[i].Value.c_str(), path.c_str());
                m_savedSettings[i] = values[i].Value;
            }
        }
        // Not the recent files: see LoadRecentFiles.
    }
}
