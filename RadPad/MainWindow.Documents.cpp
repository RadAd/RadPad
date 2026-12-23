#include "pch.h"
#include "MainWindowHelpers.h"
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.Web.Http.h>
#include <winrt/Windows.Web.Http.Headers.h>

// Documents: creating, opening, saving, closing, and reloading files changed by other programs.
namespace
{
    // A file inside a zip file (see IsArchiveItemPath), read through the shell, which opens zip files as folders.
    std::string ReadArchiveFile(std::wstring const& path)
    {
        winrt::com_ptr<IShellItem> item;
        winrt::check_hresult(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(item.put())));
        winrt::com_ptr<IStream> stream;
        winrt::check_hresult(item->BindToHandler(nullptr, BHID_Stream, IID_PPV_ARGS(stream.put())));
        std::string bytes;
        std::vector<char> buffer(1024 * 1024);
        for (;;)
        {
            ULONG read = 0;
            HRESULT hr = stream->Read(buffer.data(), static_cast<ULONG>(buffer.size()), &read);
            winrt::check_hresult(hr);
            if (bytes.size() + read > textfile::MaxFileSize)
            {
                throw winrt::hresult_error(HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE), L"The file is too large to open.");
            }
            bytes.append(buffer.data(), read);
            if (read == 0 || hr == S_FALSE)
            {
                return bytes;
            }
        }
    }
}

namespace winrt::RadPad::implementation
{
    std::wstring Document::DisplayName() const
    {
        if (Path.empty())
        {
            if (Url.empty())
            {
                return L"Untitled";
            }
            if (instance::IsUrl(Url))
            {
                return UrlFileName(Url);
            }
            return Url.substr(Url.find_last_of(L"\\/") + 1); // a file in a zip file
        }
        auto slash = Path.find_last_of(L"\\/");
        return slash == std::wstring::npos ? Path : Path.substr(slash + 1);
    }

    std::shared_ptr<Document> MainWindow::CreateDocument()
    {
        auto doc = std::make_shared<Document>();
        std::weak_ptr<Document> weakDoc = doc;
        doc->Settings = m_defaults;
        doc->Encoding = doc->SavedEncoding = m_defaultEncoding; // a file opened in it brings its own
        doc->Eol = doc->SavedEol = m_defaultEol;

        // A RichEditBox rather than a TextBox so that text can be coloured. It's used as a plain-text
        // editor: the highlighter owns all formatting, and text is copied and pasted as plain text.
        RichEditBox editor;
        editor.IsSpellCheckEnabled(false);
        editor.IsTextPredictionEnabled(false);
        editor.ClipboardCopyFormat(RichEditClipboardFormat::PlainText);
        editor.DisabledFormattingAccelerators(DisabledFormattingAccelerators::All);
        editor.Document().UndoLimit(0); // see Document::UndoStack
        editor.BorderThickness(Thickness{ 0, 0, 0, 0 });
        editor.CornerRadius(Microsoft::UI::Xaml::CornerRadius{ 0, 0, 0, 0 });
        editor.Visibility(Visibility::Collapsed);
        ScrollViewer::SetHorizontalScrollBarVisibility(editor, ScrollBarVisibility::Auto);
        ScrollViewer::SetVerticalScrollBarVisibility(editor, ScrollBarVisibility::Auto);
        if (auto accent = Application::Current().Resources().TryLookup(box_value(L"SystemAccentColor")))
        {
            // Keep find results visible while focus is in the find box.
            auto color = unbox_value<Windows::UI::Color>(accent);
            color.A = 0x80;
            editor.SelectionHighlightColorWhenNotFocused(SolidColorBrush{ color });
        }
        doc->Editor = editor;
        ApplyEditorSettings(doc);

        editor.TextChanging([this, weakDoc](RichEditBox const&, RichEditBoxTextChangingEventArgs const& e)
        {
            // Formatting changes, including our own highlighting, raise this event too; only react to edits.
            if (auto d = weakDoc.lock(); d && e.IsContentChanging())
            {
                if (!d->RefreshPending)
                {
                    // The selection hasn't been updated for this edit yet, so it's the text being replaced.
                    d->EditStart = d->SelectionStart;
                    d->EditEnd = d->SelectionEnd;
                }
                ScheduleRefresh(d);
            }
        });
        editor.SelectionChanged([this, weakDoc](auto&&, auto&&)
        {
            if (auto d = weakDoc.lock())
            {
                auto selection = d->Editor.Document().Selection();
                d->SelectionStart = selection.StartPosition();
                d->SelectionEnd = selection.EndPosition();
                if (d == CurrentDocument())
                {
                    UpdateCaretPosition();
                    if (d->Settings.HighlightTrailingWhitespace)
                    {
                        ScheduleOverlayUpdate(); // whitespace at the caret isn't highlighted
                    }
                }
            }
        });
        // Only visible text is coloured, so colour more when the view moves or grows. The editor's
        // ScrollViewer only exists once its template is applied, which doesn't happen while the
        // editor is collapsed, so look for it whenever the editor is resized (including when shown).
        editor.SizeChanged([this, weakDoc](IInspectable const& sender, auto&&)
        {
            auto d = weakDoc.lock();
            if (!d)
            {
                return;
            }
            if (!d->ScrollViewer)
            {
                if (auto viewer = FindDescendant<ScrollViewer>(sender.as<DependencyObject>()))
                {
                    d->ScrollViewer = viewer;
                    UseArrowOverScrollBars(viewer);
                    auto onViewChanged = [this, weakDoc]()
                    {
                        if (auto scrolled = weakDoc.lock())
                        {
                            ScheduleRepaint(scrolled);
                            if (scrolled == CurrentDocument())
                            {
                                UpdateEditorOverlay(); // keep the markers in step while scrolling
                            }
                        }
                    };
                    viewer.ViewChanged([onViewChanged](auto&&, auto&&) { onViewChanged(); });
                    // The extent changes when the text is laid out again, e.g. after word wrap is turned on or off,
                    // which can be after the change that caused it has finished.
                    viewer.RegisterPropertyChangedCallback(ScrollViewer::ExtentHeightProperty(), [onViewChanged](auto&&, auto&&) { onViewChanged(); });
                    viewer.RegisterPropertyChangedCallback(ScrollViewer::ExtentWidthProperty(), [onViewChanged](auto&&, auto&&) { onViewChanged(); });
                }
            }
            ScheduleRepaint(d);
        });
        editor.Paste([this, weakDoc](IInspectable const&, TextControlPasteEventArgs const& e)
        {
            // Paste without the source's formatting.
            e.Handled(true);
            PasteAsync(weakDoc);
        });
        editor.PreviewKeyDown([this, weakDoc](IInspectable const&, KeyRoutedEventArgs const& e)
        {
            bool ctrl = IsKeyDown(VK_CONTROL);
            bool shift = IsKeyDown(VK_SHIFT);
            bool alt = IsKeyDown(VK_MENU);
            int key = static_cast<int>(e.Key());
            auto d = weakDoc.lock();

            // Insert tabs ourselves instead of letting Tab move focus. With several lines selected, Tab
            // indents them; Shift+Tab outdents the selected lines, or the current line.
            if (key == VK_TAB && !ctrl && !alt && d)
            {
                if (shift || SelectionSpansLines(d->Editor))
                {
                    ChangeIndent(d, shift);
                }
                else
                {
                    InsertTab(d);
                }
                e.Handled(true);
                return;
            }
            // Enter starts the new line with the current line's indentation. Shift+Enter too, which would
            // otherwise insert a line break that isn't a new line, and Ctrl+Enter, which would skip the indentation.
            if (key == VK_RETURN && !alt && d && !d->Editor.IsReadOnly())
            {
                InsertNewLine(d->Editor);
                e.Handled(true);
                return;
            }
            // Home goes to the first non-whitespace character of the line, or to the start if already there.
            if (key == VK_HOME && !ctrl && !alt && d && SmartHome(d->Editor, shift))
            {
                e.Handled(true);
                return;
            }
            // Shift+End selects to the end of the line, without the line break.
            if (key == VK_END && shift && !ctrl && !alt && d && SelectToLineEnd(d->Editor))
            {
                e.Handled(true);
                return;
            }
            // Ctrl+Left and Ctrl+Right (with Shift, selecting) don't stop at an underscore in a word.
            if ((key == VK_LEFT || key == VK_RIGHT) && ctrl && !alt && d && MoveByWord(d->Editor, key == VK_RIGHT, shift))
            {
                e.Handled(true);
                return;
            }
            // Ctrl+Delete and Ctrl+Backspace (with or without Shift) delete up to where Ctrl+Right and Ctrl+Left would go.
            if ((key == VK_DELETE || key == VK_BACK) && ctrl && !alt && d && DeleteByWord(d->Editor, key == VK_DELETE))
            {
                e.Handled(true);
                return;
            }
            // Undo and redo use our own history (see Document::UndoStack).
            bool undo = (ctrl && !alt && key == 'Z') || (alt && !ctrl && !shift && key == VK_BACK);
            bool redo = ctrl && !alt && (key == 'Y' || (shift && key == 'Z'));
            if (d && (undo || redo))
            {
                UndoOrRedo(d, redo);
                e.Handled(true);
                return;
            }
            // F3 finds here, before RichEditBox sees it: it uses Shift+F3 to change the selection's case, as Word does,
            // which would otherwise win over the Find previous shortcut. Ctrl finds the selected text.
            if (key == VK_F3 && !alt)
            {
                if (ctrl)
                {
                    FindSelected(!shift);
                }
                else
                {
                    FindNext(!shift);
                }
                e.Handled(true);
                return;
            }
            // RichEditBox shortcuts with Alt that don't apply to plain text: Alt+A (all caps), Alt+L (list), Alt+=
            // (superscript), Alt+, and Alt+. (font size), and Alt+X (a character to and from its hex code). Not with
            // Ctrl, as Ctrl+Alt is AltGr, which types characters on many keyboards.
            if (alt && !ctrl && (key == 'A' || key == 'L' || key == 'X' || key == VK_OEM_PLUS || key == VK_OEM_COMMA || key == VK_OEM_PERIOD))
            {
                e.Handled(true);
                return;
            }
            if (!ctrl || alt)
            {
                return;
            }

            switch (key)
            {
            case VK_OEM_6:
                // Ctrl+] goes to the matching bracket (Ctrl+Shift+] selects to it), as in Visual Studio.
                // RichEditBox would otherwise use it to make the font bigger.
                if (d)
                {
                    JumpToMatchingBracket(d, shift);
                }
                e.Handled(true);
                break;
            case 'E': case 'J': case 'L': case 'R': case VK_OEM_4: case VK_OEM_COMMA: case VK_OEM_PERIOD:
                // RichEditBox shortcuts for alignment, lists and font size don't apply to plain text.
                e.Handled(true);
                break;
            case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT:
                // Ctrl+Left Shift / Ctrl+Right Shift switch the paragraph's reading direction.
                e.Handled(true);
                break;
            case 'A':
                // Ctrl+Shift+A is all caps; Ctrl+A (select all) is left alone.
                e.Handled(shift);
                break;
            case 'I':
                // Ctrl+I inserts a tab character, even when Tab inserts spaces: for files that need real tabs, such
                // as makefiles. Done here so RichEditBox's own handling (italic, or the tab control character)
                // doesn't apply. Ctrl+Shift+I does nothing.
                if (!shift && d && !d->Editor.IsReadOnly())
                {
                    InsertText(d->Editor, L"\t");
                }
                e.Handled(true);
                break;
            case 'U':
                // Ctrl+U lower case, Ctrl+Shift+U upper case (Edit > Change case), as in Visual Studio. RichEditBox's
                // Ctrl+U (underline) is turned off.
                ChangeCase(shift ? TextCase::Upper : TextCase::Lower);
                e.Handled(true);
                break;
            case VK_SPACE:
                // Ctrl+Shift+Space would insert a non-breaking space, which looks like a space but isn't one.
                e.Handled(shift);
                break;
            case VK_OEM_PLUS: case VK_ADD:
                // Handled here because RichEditBox uses Ctrl+= for subscript.
                ZoomBy(ZoomStep);
                e.Handled(true);
                break;
            case VK_OEM_MINUS: case VK_SUBTRACT:
                ZoomBy(-ZoomStep);
                e.Handled(true);
                break;
            }
        });
        editor.AddHandler(UIElement::PointerWheelChangedEvent(), box_value(PointerEventHandler{ [this](IInspectable const& sender, PointerRoutedEventArgs const& e)
        {
            if ((e.KeyModifiers() & VirtualKeyModifiers::Control) == VirtualKeyModifiers::Control)
            {
                int delta = e.GetCurrentPoint(sender.as<UIElement>()).Properties().MouseWheelDelta();
                ZoomBy(delta > 0 ? ZoomStep : -ZoomStep);
                e.Handled(true);
            }
        } }), true);
        // Double-clicking selects a word and the spaces after it; drop the spaces, so the word alone is
        // selected. A double-click on spaces still selects them. The word takes in underscores, so snake_case
        // is selected whole, as Ctrl+Left and Ctrl+Right move over it (MoveByWord).
        editor.AddHandler(UIElement::DoubleTappedEvent(), box_value(DoubleTappedEventHandler{ [](IInspectable const& sender, DoubleTappedRoutedEventArgs const&)
        {
            auto editor = sender.as<RichEditBox>();
            auto selection = editor.Document().Selection();
            if (selection.Length() == 0)
            {
                return;
            }
            int start = selection.StartPosition();
            int end = selection.EndPosition();
            hstring selected;
            selection.GetText(TextGetOptions::None, selected);
            std::wstring_view view{ selected };
            size_t last = view.find_last_not_of(L" \t ");
            if (last != std::wstring_view::npos && last + 1 < view.size() && view.find(L'\r') == std::wstring_view::npos)
            {
                end = start + static_cast<int>(last + 1);
            }

            // Grow the word over underscores and the word characters joined to them, but only when an
            // underscore joins them, so the editor's own word breaks stand otherwise.
            auto text = EditorText(editor);
            int length = static_cast<int>(text.size());
            start = std::clamp(start, 0, length);
            end = std::clamp(end, start, length);
            auto isWordChar = [](wchar_t c) { return iswalnum(c) || c == L'_'; };
            if (end > start && isWordChar(text[start]) && isWordChar(text[end - 1]))
            {
                int wordStart = start;
                int wordEnd = end;
                while (wordStart > 0 && isWordChar(text[wordStart - 1]))
                {
                    --wordStart;
                }
                while (wordEnd < length && isWordChar(text[wordEnd]))
                {
                    ++wordEnd;
                }
                if (std::find(text.begin() + wordStart, text.begin() + wordEnd, L'_') != text.begin() + wordEnd)
                {
                    start = wordStart;
                    end = wordEnd;
                }
            }

            if (start != selection.StartPosition() || end != selection.EndPosition())
            {
                selection.SetRange(start, end);
            }
        } }), true);

        TabViewItem tab;
        FontIconSource icon;
        icon.Glyph(L"");
        tab.IconSource(icon);
        // The close button is in the tab's template, so it's found once the tab is shown. It shows a dot while the
        // tab has unsaved changes, and the usual cross while the mouse is over it (UpdateCloseButton).
        tab.Loaded([this, weakDoc](IInspectable const& sender, auto&&)
        {
            auto d = weakDoc.lock();
            auto button = d ? FindDescendant<Button>(sender.as<DependencyObject>(), L"CloseButton") : nullptr;
            if (!button || button == d->CloseButton)
            {
                return;
            }
            d->CloseButton = button;
            d->CloseButtonHovered = false;
            auto hover = [this, weakDoc](bool hovered)
            {
                if (auto hoveredDoc = weakDoc.lock(); hoveredDoc && hoveredDoc->CloseButtonHovered != hovered)
                {
                    hoveredDoc->CloseButtonHovered = hovered;
                    UpdateCloseButton(hoveredDoc);
                }
            };
            button.PointerEntered([hover](auto&&, auto&&) { hover(true); });
            button.PointerExited([hover](auto&&, auto&&) { hover(false); });
            button.PointerCanceled([hover](auto&&, auto&&) { hover(false); });
            button.PointerCaptureLost([hover](auto&&, auto&&) { hover(false); });
            UpdateCloseButton(d);
        });

        doc->Tab = tab;
        tab.ContextFlyout(CreateTabMenu(weakDoc));
        m_documents.push_back(doc);
        EditorHost().Children().Append(editor);
        UpdateDocumentState(doc);
        Tabs().TabItems().Append(tab);
        Tabs().SelectedItem(tab);
        return doc;
    }

    std::shared_ptr<Document> MainWindow::CurrentDocument()
    {
        return FindDocument(Tabs().SelectedItem());
    }

    std::shared_ptr<Document> MainWindow::FindDocument(IInspectable const& tab)
    {
        if (!tab)
        {
            return nullptr;
        }
        auto it = std::find_if(m_documents.begin(), m_documents.end(), [&](auto const& d) { return d->Tab == tab; });
        return it == m_documents.end() ? nullptr : *it;
    }

    std::shared_ptr<Document> MainWindow::FindDocumentByPath(std::wstring const& path)
    {
        auto it = std::find_if(m_documents.begin(), m_documents.end(), [&](auto const& d) { return !d->Path.empty() && PathsEqual(d->Path, path); });
        return it == m_documents.end() ? nullptr : *it;
    }

    void MainWindow::OpenFile(std::wstring const& path)
    {
        // Everything that opens files (the command line, Recent files, the jump list) can also open a URL.
        if (instance::IsUrl(path))
        {
            OpenUrlAsync(path);
            return;
        }
        // Something the Open dialog let through that isn't a file (on a phone, say): its parsing name.
        if (path.starts_with(L"::"))
        {
            ShowMessageAsync(hstring{ AppName }, L"That can't be opened: only files, files inside zip files, and web addresses can.");
            return;
        }

        std::wstring fullPath = FullPath(path);
        if (IsArchiveItemPath(fullPath))
        {
            OpenArchiveFile(fullPath);
            return;
        }
        if (auto existing = FindDocumentByPath(fullPath))
        {
            Tabs().SelectedItem(existing->Tab);
            return;
        }

        textfile::LoadedText loaded;
        try
        {
            loaded = textfile::Load(fullPath);
        }
        catch (hresult_error const& e)
        {
            // A file that doesn't exist yet opens as an empty tab with its name, and saving creates it, which also
            // adds it to Recent files. If its folder doesn't exist either (ERROR_PATH_NOT_FOUND), it couldn't be
            // saved there, so that's an error.
            if (e.code() == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND))
            {
                ShowLoadedText({}, fullPath, {});
                return;
            }
            // Administrators may be able to open it. Opening a folder is also "access denied", but that wouldn't help.
            DWORD attributes = GetFileAttributesW(fullPath.c_str());
            bool isFolder = attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY);
            if (e.code() == HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED) && !isFolder && !instance::IsElevated())
            {
                OfferToOpenElevatedAsync(fullPath);
                return;
            }
            ShowMessageAsync(hstring{ AppName }, hstring{ std::format(L"Couldn't open \"{}\".\n\n{}", fullPath, std::wstring_view{ e.message() }) });
            return;
        }

        ShowLoadedText(loaded, fullPath, {});
        SHAddToRecentDocs(SHARD_PATHW, fullPath.c_str());
        AddRecentFile(fullPath);
    }

    fire_and_forget MainWindow::OfferToOpenElevatedAsync(std::wstring path)
    {
        auto strong = get_strong();
        ContentDialog dialog;
        dialog.Title(box_value(hstring{ AppName }));
        TextBlock content;
        content.Text(std::format(L"You don't have permission to open \"{}\".\n\nOpen it in a RadPad window running as administrator?", path));
        content.TextWrapping(TextWrapping::Wrap);
        dialog.Content(content);
        dialog.PrimaryButtonText(L"Open as administrator");
        dialog.CloseButtonText(L"Cancel");
        dialog.DefaultButton(ContentDialogButton::Primary);
        if (co_await ShowDialogAsync(dialog) != ContentDialogResult::Primary)
        {
            co_return;
        }

        // Windows asks for permission (or an administrator's password). The new process opens the file in an elevated
        // window that's already open, if there is one (see instance::ForwardCommandLineToExistingWindow).
        std::wstring exe = instance::IsPackaged() ? ExecutionAliasPath() : ExePath();
        std::wstring parameters = L"\"" + path + L"\"";
        SHELLEXECUTEINFOW info{ sizeof(info) };
        info.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
        info.hwnd = WindowHandle();
        info.lpVerb = L"runas";
        info.lpFile = exe.c_str();
        info.lpParameters = parameters.c_str();
        info.nShow = SW_SHOWNORMAL;
        if (!ShellExecuteExW(&info))
        {
            DWORD error = GetLastError();
            if (error != ERROR_CANCELLED) // the user said no
            {
                ShowMessageAsync(hstring{ AppName }, hstring{ std::format(L"Couldn't start RadPad as administrator.\n\n{}", std::wstring_view{ hresult_error(HRESULT_FROM_WIN32(error)).message() }) });
            }
        }
    }

    void MainWindow::OpenArchiveFile(std::wstring const& path)
    {
        // Into a read-only tab, as a download is: it isn't tied to a file, so saving it asks where, and the saved
        // copy can then be edited. Its path through the zip file stands in for the address, in Recent files and
        // the saved session.
        if (auto it = std::find_if(m_documents.begin(), m_documents.end(), [&](auto const& d) { return !d->Url.empty() && PathsEqual(d->Url, path); }); it != m_documents.end())
        {
            Tabs().SelectedItem((*it)->Tab);
            return;
        }
        textfile::LoadedText loaded;
        try
        {
            loaded = textfile::FromBytes(ReadArchiveFile(path));
        }
        catch (hresult_error const& e)
        {
            ShowMessageAsync(hstring{ AppName }, hstring{ std::format(L"Couldn't open \"{}\".\n\n{}", path, std::wstring_view{ e.message() }) });
            return;
        }
        ShowLoadedText(loaded, {}, path);
        AddRecentFile(path);
    }

    void MainWindow::ShowLoadedText(textfile::LoadedText const& loaded, std::wstring const& path, std::wstring const& url)
    {
        // Into the current tab if it's an untouched blank document, as Notepad does, or a new one. Not one that's
        // on its way to another window (or being closed), which would take the file with it.
        auto doc = CurrentDocument();
        if (!doc || !doc->Path.empty() || !doc->Url.empty() || doc->IsDirty || doc->IsClosing || doc->AskingToReload || !EditorText(doc->Editor).empty())
        {
            doc = CreateDocument();
        }

        doc->Path = path;
        doc->Url = url;
        doc->Encoding = doc->SavedEncoding = loaded.Encoding;
        doc->Eol = doc->SavedEol = loaded.Eol;
        doc->MixedEol = loaded.MixedEol;
        doc->Language = syntax::LanguageFromPath(path.empty() ? doc->DisplayName() : path);
        doc->Editor.Document().SetText(TextSetOptions::None, loaded.Text);
        doc->SavedText = EditorText(doc->Editor);
        doc->DiskStamp = path.empty() ? std::nullopt : FileStamp(path);
        doc->PendingDiskStamp.reset();
        doc->DeletedOnDisk = false;
        Select(doc->Editor, 0, 0);
        UpdateHighlighting(doc, true);
        ClearUndoHistory(doc);
        UpdateReadOnly(doc);
        UpdateDocumentState(doc);
        if (doc == CurrentDocument())
        {
            UpdateStatusBar();
            StatusMessageText().Text(DocumentMessage(doc)); // mixed line endings
        }
    }

    fire_and_forget MainWindow::OpenUrlAsync(std::wstring url)
    {
        // Downloaded into a read-only tab, which isn't tied to a file: saving it asks where, as for a new
        // document, and the saved copy can then be edited.
        if (auto it = std::find_if(m_documents.begin(), m_documents.end(), [&](auto const& d) { return d->Url == url; }); it != m_documents.end())
        {
            Tabs().SelectedItem((*it)->Tab);
            co_return;
        }
        // Opened again while it's still downloading: the first download will show it.
        if (std::find(m_downloadingUrls.begin(), m_downloadingUrls.end(), url) != m_downloadingUrls.end())
        {
            co_return;
        }
        m_downloadingUrls.push_back(url);

        auto strong = get_strong();
        apartment_context ui;
        StatusMessageText().Text(std::format(L"Downloading {}...", url));
        textfile::LoadedText loaded;
        std::wstring error;
        try
        {
            Windows::Web::Http::HttpClient client;
            auto response = co_await client.GetAsync(Uri{ url }, Windows::Web::Http::HttpCompletionOption::ResponseHeadersRead);
            auto length = response.Content().Headers().ContentLength();
            if (!response.IsSuccessStatusCode())
            {
                error = std::format(L"The server answered {} {}.", static_cast<int>(response.StatusCode()), std::wstring_view{ response.ReasonPhrase() });
            }
            else if (length && length.Value() > textfile::MaxFileSize)
            {
                error = L"The file is too large to open.";
            }
            else
            {
                // Read a piece at a time, stopping once it's too large: without a Content-Length (a chunked
                // download, say) there's no knowing how large it is until it's been read.
                auto stream = co_await response.Content().ReadAsInputStreamAsync();
                Windows::Storage::Streams::Buffer chunk(1024 * 1024);
                std::string bytes;
                for (;;)
                {
                    auto read = co_await stream.ReadAsync(chunk, chunk.Capacity(), Windows::Storage::Streams::InputStreamOptions::Partial);
                    if (read.Length() == 0)
                    {
                        break;
                    }
                    if (bytes.size() + read.Length() > textfile::MaxFileSize)
                    {
                        error = L"The file is too large to open.";
                        break;
                    }
                    bytes.append(reinterpret_cast<char const*>(read.data()), read.Length());
                }
                stream.Close();
                if (error.empty())
                {
                    loaded = textfile::FromBytes(bytes);
                }
            }
        }
        catch (hresult_error const& e)
        {
            error = e.message();
        }
        co_await ui;
        std::erase(m_downloadingUrls, url);
        StatusMessageText().Text(L"");
        if (m_closed)
        {
            co_return;
        }
        if (!error.empty())
        {
            ShowMessageAsync(hstring{ AppName }, hstring{ std::format(L"Couldn't download \"{}\".\n\n{}", url, error) });
            co_return;
        }

        ShowLoadedText(loaded, {}, url);
        AddRecentFile(url);
    }

    fire_and_forget MainWindow::AskForUrlAsync()
    {
        auto strong = get_strong();
        TextBox urlBox;
        urlBox.Header(box_value(L"Address"));
        urlBox.PlaceholderText(L"https://");
        urlBox.MinWidth(400);
        // Filled in from the clipboard when it holds an address.
        try
        {
            auto content = Clipboard::GetContent();
            if (content.Contains(StandardDataFormats::Text()))
            {
                std::wstring text{ co_await content.GetTextAsync() };
                if (instance::IsUrl(text) && text.find_first_of(L" \t\r\n") == std::wstring::npos)
                {
                    urlBox.Text(text);
                }
            }
        }
        catch (hresult_error const&)
        {
        }
        urlBox.Loaded([weakBox = make_weak(urlBox)](auto&&, auto&&)
        {
            if (auto box = weakBox.get())
            {
                box.Focus(FocusState::Programmatic);
                box.SelectAll();
            }
        });

        ContentDialog dialog;
        dialog.Title(box_value(L"Open URL"));
        dialog.Content(urlBox);
        dialog.PrimaryButtonText(L"Open");
        dialog.CloseButtonText(L"Cancel");
        dialog.DefaultButton(ContentDialogButton::Primary);
        if (co_await ShowDialogAsync(dialog) != ContentDialogResult::Primary)
        {
            co_return;
        }

        std::wstring url{ urlBox.Text() };
        url.erase(0, url.find_first_not_of(L" \t"));
        url.erase(url.find_last_not_of(L" \t") + 1);
        if (!instance::IsUrl(url))
        {
            ShowMessageAsync(hstring{ AppName }, hstring{ std::format(L"\"{}\" isn't a web address. It should start with http:// or https://.", url) });
            co_return;
        }
        OpenUrlAsync(url);
    }

    void MainWindow::OpenWithDialog()
    {
        try
        {
            // In the current tab's folder, if it has one.
            auto current = CurrentDocument();
            for (auto const& path : ShowOpenFileDialog(WindowHandle(), current ? OpenDialogFolderFor(!current->Path.empty() ? current->Path : current->Url) : std::wstring{}))
            {
                OpenFile(path);
            }
        }
        catch (hresult_error const& e)
        {
            ShowMessageAsync(hstring{ AppName }, e.message());
        }
    }

    bool MainWindow::SaveDocument(std::shared_ptr<Document> const& doc, bool saveAs)
    {
        std::wstring path = doc->Path;
        TextEncoding encoding = doc->Encoding;

        if (saveAs || path.empty())
        {
            try
            {
                // A new document is suggested the first extension of its language, or .txt; a downloaded
                // one, its name in the URL.
                std::wstring suggested = doc->DisplayName();
                if (doc->Path.empty() && doc->Url.empty())
                {
                    auto patterns = syntax::LanguagePatterns(doc->Language);
                    bool hasExtension = !patterns.empty() && patterns.front().starts_with(L"*.");
                    suggested = L"Untitled." + (hasExtension ? patterns.front().substr(2) : std::wstring{ L"txt" });
                }
                auto result = ShowSaveFileDialog(WindowHandle(), DialogFolderFor(!doc->Path.empty() ? doc->Path : doc->Url), suggested, doc->Encoding, doc->Language);
                if (!result)
                {
                    return false;
                }
                path = result->Path;
                encoding = result->Encoding;
            }
            catch (hresult_error const& e)
            {
                ShowMessageAsync(hstring{ AppName }, e.message());
                return false;
            }
        }

        // Two tabs for one file would overwrite each other's saves, and each would see the other's as a change
        // by another program.
        if (auto other = FindDocumentByPath(path); other && other != doc)
        {
            ShowMessageAsync(hstring{ AppName }, hstring{ std::format(L"\"{}\" is open in another tab, so this tab wasn't saved over it.\n\n"
                                                                      L"Close that tab first, or save this one under another name.", path) });
            return false;
        }

        std::wstring text = EditorText(doc->Editor);
        try
        {
            textfile::Save(path, text, encoding, doc->Eol);
        }
        catch (hresult_error const& e)
        {
            ShowMessageAsync(hstring{ AppName }, hstring{ std::format(L"Couldn't save \"{}\".\n\n{}", path, std::wstring_view{ e.message() }) });
            return false;
        }

        bool pathChanged = !PathsEqual(path, doc->Path);
        doc->Path = path;
        doc->Url.clear(); // a downloaded document is now this file, and can be edited
        doc->Encoding = doc->SavedEncoding = encoding;
        doc->SavedEol = doc->Eol;
        doc->SavedText = std::move(text);
        doc->DiskStamp = FileStamp(path); // our own save isn't a change by another program
        doc->PendingDiskStamp.reset();
        bool hadMessage = std::exchange(doc->DeletedOnDisk, false) | std::exchange(doc->MixedEol, false);
        if (hadMessage && doc == CurrentDocument())
        {
            StatusMessageText().Text(L""); // no longer true that it was deleted, or that its line endings are mixed
        }
        UpdateReadOnly(doc); // saved under a new name, it's that file's attribute
        UpdateDocumentState(doc);

        // Saving under a new name switches to its extension's language, unless that would turn highlighting off.
        if (auto language = syntax::LanguageFromPath(path); pathChanged && language != syntax::PlainText && language != doc->Language)
        {
            SetLanguage(doc, language);
        }
        if (doc == CurrentDocument())
        {
            UpdateStatusBar();
        }
        SHAddToRecentDocs(SHARD_PATHW, path.c_str());
        AddRecentFile(path);
        if (PathsEqual(path, ToolsFilePath()))
        {
            ReloadTools(); // edited with Tools > Edit tools
        }
        return true;
    }

    void MainWindow::CheckFilesOnDisk()
    {
        auto documents = m_documents; // reloading can't change the list, but a dialog's continuation might
        for (auto const& doc : documents)
        {
            CheckDocumentFile(doc);
        }
    }

    void MainWindow::CheckDocumentFile(std::shared_ptr<Document> const& doc)
    {
        // Runs every second for each open file. As for the tools file, acts once a change has stayed the
        // same for a tick, so a program part-way through writing the file isn't caught.
        if (doc->Path.empty() || doc->AskingToReload || doc->IsClosing)
        {
            return;
        }
        if (IsReadOnlyFile(doc->Path) != doc->ReadOnly)
        {
            UpdateReadOnly(doc); // changed in Explorer, say; that doesn't change the stamp
        }
        auto stamp = FileStamp(doc->Path);
        if (stamp == doc->DiskStamp)
        {
            doc->PendingDiskStamp.reset();
            return;
        }
        if (!doc->PendingDiskStamp || stamp != *doc->PendingDiskStamp)
        {
            doc->PendingDiskStamp = stamp;
            return;
        }

        if (!stamp)
        {
            // Deleted (or renamed or moved). Keep the text, marked unsaved so saving puts the file back.
            doc->PendingDiskStamp.reset();
            doc->DiskStamp.reset();
            doc->DeletedOnDisk = true;
            UpdateDocumentState(doc);
            if (doc == CurrentDocument())
            {
                StatusMessageText().Text(DeletedMessage(doc)); // and when its tab is next shown (OnCurrentDocumentChanged)
            }
            return;
        }
        // A file that was deleted and has come back marks the tab unsaved (see DeletedOnDisk) without any edits
        // to lose, so only edits count here: the text, encoding or line endings differing from the saved file.
        bool hasEdits = EditorText(doc->Editor) != doc->SavedText || doc->Encoding != doc->SavedEncoding || doc->Eol != doc->SavedEol;
        if (hasEdits)
        {
            // Unsaved changes would be lost, so ask. One question at a time: try again next tick if a
            // dialog is already open.
            if (!m_dialogOpen)
            {
                AskToReloadAsync(doc, stamp);
            }
            return;
        }
        ReloadDocument(doc);
    }

    fire_and_forget MainWindow::AskToReloadAsync(std::shared_ptr<Document> doc, std::optional<std::pair<uint64_t, uint64_t>> stamp)
    {
        auto strong = get_strong();
        doc->AskingToReload = true;
        Tabs().SelectedItem(doc->Tab);

        ContentDialog dialog;
        dialog.Title(box_value(hstring{ AppName }));
        dialog.Content(box_value(hstring{ std::format(L"\"{}\" has been changed by another program.\n\nReload it? Your unsaved changes will be replaced, though Undo can bring them back.", doc->Path) }));
        dialog.PrimaryButtonText(L"Reload");
        dialog.CloseButtonText(L"Keep my version");
        dialog.DefaultButton(ContentDialogButton::Close);
        auto result = co_await ShowDialogAsync(dialog);

        doc->AskingToReload = false;
        doc->PendingDiskStamp.reset();
        if (result == ContentDialogResult::Primary)
        {
            ReloadDocument(doc);
        }
        else
        {
            doc->DiskStamp = stamp; // don't ask again until the file changes again
            if (std::exchange(doc->DeletedOnDisk, false))
            {
                // It was deleted and has come back: the tab stays unsaved for its edits, but no longer as deleted.
                if (doc == CurrentDocument())
                {
                    StatusMessageText().Text(L"");
                }
                UpdateReadOnly(doc);
                UpdateDocumentState(doc);
            }
        }
    }

    void MainWindow::UpdateReadOnly(std::shared_ptr<Document> const& doc)
    {
        // Follows the file's read-only attribute and the user's permission to write it. A downloaded document
        // is read-only until it's saved. A tab being moved to another window stays read-only until that's
        // done (see MoveTabToNewProcessAsync).
        doc->ReadOnly = !doc->Url.empty() || (!doc->Path.empty() && IsReadOnlyFile(doc->Path));
        doc->CanWrite = doc->Path.empty() || doc->DeletedOnDisk || CanWriteFile(doc->Path);
        if (!doc->IsClosing)
        {
            doc->Editor.IsReadOnly(doc->ReadOnly || !doc->CanWrite);
        }
        if (doc == CurrentDocument())
        {
            UpdateReadOnlyItem(doc);
        }
    }

    void MainWindow::UpdateReadOnlyItem(std::shared_ptr<Document> const& doc)
    {
        // Without permission to write the file, the attribute makes no difference, so it can't be changed.
        auto item = ReadOnlyItem();
        item.IsChecked(doc->ReadOnly || !doc->CanWrite);
        item.IsEnabled(!doc->Path.empty() && doc->CanWrite);
        item.Text(!doc->Url.empty() ? (instance::IsUrl(doc->Url) ? L"Read-only (downloaded; save a copy to edit)" : L"Read-only (in a zip file; save a copy to edit)")
                  : doc->CanWrite   ? L"Read-only"
                                    : L"Read-only (no permission to change the file)");
    }

    bool MainWindow::ReloadDocument(std::shared_ptr<Document> const& doc)
    {
        // Replaces the text with the file's, as one undoable edit, keeping the caret and scroll position.
        auto stamp = FileStamp(doc->Path);
        doc->PendingDiskStamp.reset();
        // Also when reading fails, so a file that can't be read isn't retried every second. But not when the
        // file has gone (deleted while the reload question was showing, say): the old stamp is kept, so the
        // next checks see it has gone and mark the tab as deleted (see CheckDocumentFile).
        if (stamp)
        {
            doc->DiskStamp = stamp;
        }
        textfile::LoadedText loaded;
        try
        {
            loaded = textfile::Load(doc->Path);
        }
        catch (hresult_error const& e)
        {
            StatusMessageText().Text(std::format(L"Couldn't reload {}: {}", doc->DisplayName(), std::wstring_view{ e.message() }));
            return false;
        }

        auto editor = doc->Editor;
        auto oldText = EditorText(editor);
        auto newText = textfile::NormalizeLineBreaks(loaded.Text);
        if (oldText != newText)
        {
            // Only the part that changed is replaced, so the caret, highlighting and undo record stay small.
            size_t prefix = 0;
            while (prefix < oldText.size() && prefix < newText.size() && oldText[prefix] == newText[prefix])
            {
                ++prefix;
            }
            size_t suffix = 0;
            while (suffix < oldText.size() - prefix && suffix < newText.size() - prefix
                && oldText[oldText.size() - 1 - suffix] == newText[newText.size() - 1 - suffix])
            {
                ++suffix;
            }
            size_t oldEnd = oldText.size() - suffix;
            int delta = static_cast<int>(newText.size()) - static_cast<int>(oldText.size());

            // The caret moves with the text after the change; inside the change it goes to its start.
            int caret = SelectionStart(editor);
            if (caret >= static_cast<int>(oldEnd))
            {
                caret += delta;
            }
            else if (caret > static_cast<int>(prefix))
            {
                caret = static_cast<int>(prefix);
            }

            double horizontal = doc->ScrollViewer ? doc->ScrollViewer.HorizontalOffset() : 0;
            double vertical = doc->ScrollViewer ? doc->ScrollViewer.VerticalOffset() : 0;
            WritableScope writable{ editor }; // a read-only file is still kept up to date
            doc->StartNewUndoRecord = true;
            Select(editor, static_cast<int>(prefix), static_cast<int>(oldEnd - prefix));
            InsertText(editor, std::wstring_view{ newText }.substr(prefix, newText.size() - suffix - prefix));
            doc->StartNewUndoRecord = true;
            Select(editor, std::clamp(caret, 0, static_cast<int>(newText.size())), 0);

            // Selecting scrolls the caret into view; put the view back where it was once that's done.
            if (auto viewer = doc->ScrollViewer)
            {
                DispatcherQueue().TryEnqueue(Microsoft::UI::Dispatching::DispatcherQueuePriority::Low, [viewer, horizontal, vertical]
                {
                    viewer.ChangeView(horizontal, vertical, nullptr, true);
                });
            }
        }

        doc->SavedText = newText;
        doc->Encoding = doc->SavedEncoding = loaded.Encoding;
        doc->Eol = doc->SavedEol = loaded.Eol;
        doc->MixedEol = loaded.MixedEol;
        doc->DeletedOnDisk = false;
        UpdateDocumentState(doc);
        if (doc == CurrentDocument())
        {
            UpdateStatusBar();
            StatusMessageText().Text(std::format(L"Reloaded {}: it was changed by another program{}", doc->DisplayName(),
                                                 doc->MixedEol ? L". It has mixed line endings; saving makes them all " + std::wstring{ textfile::LineEndingName(doc->Eol) } : L""));
        }
        return true;
    }

    void MainWindow::SaveAll()
    {
        auto documents = m_documents;
        for (auto const& doc : documents)
        {
            if (doc->IsDirty)
            {
                Tabs().SelectedItem(doc->Tab);
                if (!SaveDocument(doc, false))
                {
                    return;
                }
            }
        }
    }

    IAsyncOperation<bool> MainWindow::ConfirmCloseDocumentAsync(std::shared_ptr<Document> doc)
    {
        if (!doc->IsDirty)
        {
            co_return true;
        }

        auto strong = get_strong();
        Tabs().SelectedItem(doc->Tab);

        ContentDialog dialog;
        dialog.Title(box_value(hstring{ AppName }));
        dialog.Content(box_value(hstring{ L"Do you want to save changes to " + doc->DisplayName() + L"?" }));
        dialog.PrimaryButtonText(L"Save");
        dialog.SecondaryButtonText(L"Don't save");
        dialog.CloseButtonText(L"Cancel");
        dialog.DefaultButton(ContentDialogButton::Primary);

        auto result = co_await ShowDialogAsync(dialog);
        if (result == ContentDialogResult::Primary)
        {
            co_return SaveDocument(doc, false);
        }
        co_return result == ContentDialogResult::Secondary;
    }

    fire_and_forget MainWindow::CloseDocumentAsync(std::shared_ptr<Document> doc)
    {
        if (doc->IsClosing)
        {
            co_return;
        }

        auto strong = get_strong();
        doc->IsClosing = true;
        bool canClose = co_await ConfirmCloseDocumentAsync(doc);
        doc->IsClosing = false;
        if (canClose)
        {
            RemoveDocument(doc);
        }
    }

    fire_and_forget MainWindow::CloseDocumentsAsync(std::vector<std::shared_ptr<Document>> docs, std::shared_ptr<Document> keep)
    {
        // Closes the documents in order, asking about unsaved changes; Cancel stops at that document.
        auto strong = get_strong();
        // Tabs can be closed, or moved to another window, while a save prompt is open, so each is looked for
        // again after each one.
        auto inWindow = [this](std::shared_ptr<Document> const& doc)
        {
            return std::find(m_documents.begin(), m_documents.end(), doc) != m_documents.end();
        };
        for (auto const& doc : docs)
        {
            if (m_closed)
            {
                co_return;
            }
            if (doc->IsClosing || !inWindow(doc))
            {
                continue;
            }
            doc->IsClosing = true;
            bool canClose = co_await ConfirmCloseDocumentAsync(doc);
            doc->IsClosing = false;
            if (!canClose)
            {
                co_return;
            }
            if (inWindow(doc))
            {
                RemoveDocument(doc);
            }
        }
        if (!m_closed && inWindow(keep))
        {
            Tabs().SelectedItem(keep->Tab);
        }
    }

    void MainWindow::OpenContainingFolder(std::wstring const& path)
    {
        // Opens Explorer with the file selected.
        PIDLIST_ABSOLUTE item = ILCreateFromPathW(path.c_str());
        HRESULT hr = item ? SHOpenFolderAndSelectItems(item, 0, nullptr, 0) : HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
        if (item)
        {
            ILFree(item);
        }
        if (FAILED(hr))
        {
            ShowMessageAsync(hstring{ AppName }, hstring{ std::format(L"Couldn't open the folder containing \"{}\".\n\n{}", path, std::wstring_view{ hresult_error(hr).message() }) });
        }
    }

    void MainWindow::RemoveDocument(std::shared_ptr<Document> const& doc)
    {
        uint32_t index = 0;
        if (Tabs().TabItems().IndexOf(doc->Tab, index))
        {
            Tabs().TabItems().RemoveAt(index);
        }
        if (EditorHost().Children().IndexOf(doc->Editor, index))
        {
            EditorHost().Children().RemoveAt(index);
        }
        std::erase(m_documents, doc);
        std::erase(m_tabCycle, doc);
        EndTabCycle();
        NoteRecentTab(CurrentDocument()); // also drops the closed document

        // Like Notepad, closing the last tab closes the window. Not straight away: this can be in the middle of
        // dropping this window's last tab on another window, which closes this one itself when it's done.
        // No questions when it does close, as there's nothing to save, but only then: if a tab has been opened
        // meanwhile (a file forwarded from Explorer, say), the window stays, and closing it later must still ask.
        if (m_documents.empty())
        {
            DispatcherQueue().TryEnqueue([self = get_strong()]
            {
                if (!self->m_closed && self->m_documents.empty())
                {
                    self->m_forceClose = true;
                    self->Close();
                }
            });
        }
    }
}
