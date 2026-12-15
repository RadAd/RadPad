#include "pch.h"
#include "MainWindowHelpers.h"

// The find and replace panel.
namespace winrt::RadPad::implementation
{
    void MainWindow::ShowFindPanel(bool showReplace)
    {
        FindPanel().Visibility(Visibility::Visible);
        auto replaceVisibility = showReplace ? Visibility::Visible : Visibility::Collapsed;
        ReplaceBox().Visibility(replaceVisibility);
        ReplaceButtons().Visibility(replaceVisibility);
        StatusMessageText().Text(L"");

        if (auto doc = CurrentDocument())
        {
            m_incrementalStart = SelectionStart(doc->Editor); // incremental search finds from here
            std::wstring selected = SelectedText(doc->Editor);
            if (!selected.empty() && std::wstring_view{ selected }.find(L'\r') == std::wstring_view::npos)
            {
                // With regular expressions on, escaped so the pattern finds this exact text.
                FindBox().Text(IsChecked(RegexCheck()) ? EscapeRegex(selected) : selected);
            }
        }
        FindBox().Focus(FocusState::Programmatic);
        FindBox().SelectAll();
        ScheduleOverlayUpdate(); // the highlighted matches
    }

    void MainWindow::HideFindPanel()
    {
        FindPanel().Visibility(Visibility::Collapsed);
        ScheduleOverlayUpdate(); // without the highlighted matches
        if (auto doc = CurrentDocument())
        {
            FocusEditor(doc);
        }
    }

    bool MainWindow::IsFocusWithin(UIElement const& element)
    {
        auto focused = FocusManager::GetFocusedElement(Content().XamlRoot()).try_as<DependencyObject>();
        while (focused)
        {
            if (focused == element)
            {
                return true;
            }
            focused = VisualTreeHelper::GetParent(focused);
        }
        return false;
    }

    void MainWindow::FindSelected(bool forward)
    {
        // Ctrl+F3 and Ctrl+Shift+F3: the selected text becomes the search text, and the next (or previous) match is
        // found. With nothing selected, the word at the caret is used, and selected so the search starts after it.
        auto doc = CurrentDocument();
        if (!doc)
        {
            return;
        }
        std::wstring selected = SelectedText(doc->Editor);
        if (selected.empty())
        {
            if (!SelectWordAtCaret(doc->Editor))
            {
                StatusMessageText().Text(L"Select the text to find");
                return;
            }
            selected = SelectedText(doc->Editor);
        }
        if (selected.find(L'\r') != std::wstring::npos)
        {
            StatusMessageText().Text(L"Can't search for text across lines: select part of one line");
            return;
        }
        // With regular expressions on, escaped so the pattern finds this exact text.
        FindBox().Text(IsChecked(RegexCheck()) ? EscapeRegex(selected) : selected);
        FindNext(forward);
    }

    bool MainWindow::FindNext(bool forward, bool incremental)
    {
        // incremental: from FindBox_TextChanged, as the search text is typed. The match is selected without moving
        // focus from the find box, and doesn't become where the next incremental search starts.
        auto doc = CurrentDocument();
        if (!doc)
        {
            return false;
        }

        std::wstring needle{ FindBox().Text() };
        if (needle.empty())
        {
            ShowFindPanel(false);
            return false;
        }

        bool wrap = IsChecked(WrapAroundCheck());
        bool wholeWord = IsChecked(WholeWordCheck());
        size_t start = static_cast<size_t>(SelectionStart(doc->Editor));
        size_t length = static_cast<size_t>(std::max(SelectionLength(doc->Editor), 0));
        size_t pos = std::wstring::npos;
        size_t matchLength = needle.size();

        if (IsChecked(RegexCheck()))
        {
            auto pattern = FindPattern();
            if (!pattern)
            {
                return false;
            }
            auto text = ForRegex(EditorText(doc->Editor));
            std::optional<std::pair<size_t, size_t>> match;
            try
            {
                if (forward)
                {
                    match = RegexSearch(text, *pattern, start + length, wholeWord);
                    // An empty match (^, say) right where the caret is would be found again and again; move on.
                    if (match && length == 0 && match->first == start && match->second == 0)
                    {
                        match = RegexSearch(text, *pattern, start + 1, wholeWord);
                    }
                    if (!match && wrap)
                    {
                        match = RegexSearch(text, *pattern, 0, wholeWord);
                    }
                }
                else
                {
                    // The last match starting before the selection; with wrap around, else the last of all.
                    std::optional<std::pair<size_t, size_t>> before, last;
                    for (std::wsregex_iterator it(text.cbegin(), text.cend(), *pattern), end; it != end; ++it)
                    {
                        std::pair<size_t, size_t> found{ static_cast<size_t>(it->position(0)), static_cast<size_t>(it->length(0)) };
                        if (wholeWord && !IsWholeWord(text, found.first, found.second))
                        {
                            continue;
                        }
                        if (found.first < start)
                        {
                            before = found;
                        }
                        last = found;
                    }
                    match = before ? before : wrap ? last : std::nullopt;
                }
            }
            catch (std::regex_error const& e)
            {
                StatusMessageText().Text(L"Can't search: " + RegexErrorText(e));
                return false;
            }
            if (match)
            {
                pos = match->first;
                matchLength = match->second;
            }
        }
        else
        {
            std::wstring haystack = EditorText(doc->Editor);
            if (!IsChecked(MatchCaseCheck()))
            {
                haystack = ToLower(std::move(haystack));
                needle = ToLower(std::move(needle));
            }
            if (forward)
            {
                pos = FindText(haystack, needle, start + length, true, wholeWord);
                if (pos == std::wstring::npos && wrap)
                {
                    pos = FindText(haystack, needle, 0, true, wholeWord);
                }
            }
            else
            {
                pos = start > 0 ? FindText(haystack, needle, start - 1, false, wholeWord) : std::wstring::npos;
                if (pos == std::wstring::npos && wrap)
                {
                    pos = FindText(haystack, needle, std::wstring::npos, false, wholeWord);
                }
            }
        }

        if (pos == std::wstring::npos)
        {
            StatusMessageText().Text(std::format(L"Cannot find \"{}\"", std::wstring_view{ FindBox().Text() }));
            return false;
        }

        StatusMessageText().Text(L"");
        if (incremental)
        {
            SelectAndReveal(doc->Editor, doc->ScrollViewer, static_cast<int>(pos), static_cast<int>(matchLength));
            return true;
        }
        m_incrementalStart = static_cast<int>(pos); // typing more in the find box carries on from this match
        bool returnFocusToFindBox = IsFocusWithin(FindPanel());
        SelectAndReveal(doc->Editor, doc->ScrollViewer, static_cast<int>(pos), static_cast<int>(matchLength));
        doc->Editor.Focus(FocusState::Programmatic);
        if (returnFocusToFindBox)
        {
            DispatcherQueue().TryEnqueue([this, strong = get_strong()] { FindBox().Focus(FocusState::Programmatic); });
        }
        return true;
    }

    std::optional<std::wregex> MainWindow::FindPattern()
    {
        // The find box as a regular expression; a mistake in it is shown in the status bar.
        auto flags = std::regex_constants::ECMAScript;
        if (!IsChecked(MatchCaseCheck()))
        {
            flags |= std::regex_constants::icase;
        }
        try
        {
            return std::wregex{ std::wstring{ FindBox().Text() }, flags };
        }
        catch (std::regex_error const& e)
        {
            StatusMessageText().Text(L"Invalid regular expression: " + RegexErrorText(e));
            return std::nullopt;
        }
    }

    void MainWindow::ReplaceOne()
    {
        auto doc = CurrentDocument();
        std::wstring needle{ FindBox().Text() };
        if (!doc || needle.empty())
        {
            return;
        }
        if (doc->Editor.IsReadOnly())
        {
            // InsertText would change the text anyway, as it doesn't go through the editor's own typing.
            StatusMessageText().Text(L"Can't replace: this tab is read-only");
            return;
        }

        // Replace the selection if it's a match (found by Find next), then find the next one. The replacement is
        // its own undo step: the typing before it is recorded first, and neither it nor typing after joins it.
        UpdateHighlighting(doc, false);
        doc->StartNewUndoRecord = true;
        size_t start = static_cast<size_t>(SelectionStart(doc->Editor));
        size_t length = static_cast<size_t>(std::max(SelectionLength(doc->Editor), 0));
        bool wholeWord = IsChecked(WholeWordCheck());
        if (IsChecked(RegexCheck()))
        {
            auto pattern = FindPattern();
            if (!pattern)
            {
                return;
            }
            auto text = ForRegex(EditorText(doc->Editor));
            try
            {
                std::wsmatch match;
                auto flags = std::regex_constants::match_continuous | (start > 0 ? std::regex_constants::match_prev_avail : std::regex_constants::match_default);
                if (start <= text.size() && std::regex_search(text.cbegin() + start, text.cend(), match, *pattern, flags)
                    && static_cast<size_t>(match.length(0)) == length && (!wholeWord || IsWholeWord(text, start, length)))
                {
                    auto replacement = match.format(ReplacementWithEscapes(ReplaceBox().Text()));
                    InsertText(doc->Editor, textfile::NormalizeLineBreaks(replacement));
                }
            }
            catch (std::regex_error const& e)
            {
                StatusMessageText().Text(L"Can't replace: " + RegexErrorText(e));
                return;
            }
        }
        else
        {
            std::wstring selected = SelectedText(doc->Editor);
            bool matches = IsChecked(MatchCaseCheck()) ? selected == needle : ToLower(selected) == ToLower(needle);
            if (matches && (!wholeWord || IsWholeWord(EditorText(doc->Editor), start, length)))
            {
                InsertText(doc->Editor, ReplaceBox().Text());
            }
        }
        UpdateHighlighting(doc, false);
        doc->StartNewUndoRecord = true;
        FindNext(true);
    }

    void MainWindow::ReplaceAll()
    {
        auto doc = CurrentDocument();
        std::wstring needle{ FindBox().Text() };
        if (!doc || needle.empty())
        {
            return;
        }
        if (doc->Editor.IsReadOnly())
        {
            StatusMessageText().Text(L"Can't replace: this tab is read-only");
            return;
        }

        std::wstring text = EditorText(doc->Editor);
        std::wstring result;
        size_t count = 0;
        bool wholeWord = IsChecked(WholeWordCheck());
        if (IsChecked(RegexCheck()))
        {
            auto pattern = FindPattern();
            if (!pattern)
            {
                return;
            }
            try
            {
                auto searchText = ForRegex(text);
                if (!wholeWord)
                {
                    count = static_cast<size_t>(std::distance(std::wsregex_iterator(searchText.cbegin(), searchText.cend(), *pattern), std::wsregex_iterator()));
                    if (count > 0)
                    {
                        result = textfile::NormalizeLineBreaks(std::regex_replace(searchText, *pattern, ReplacementWithEscapes(ReplaceBox().Text())));
                    }
                }
                else
                {
                    // regex_replace can't skip matches, so the whole-word ones are replaced one by one.
                    auto replacement = ReplacementWithEscapes(ReplaceBox().Text());
                    size_t last = 0;
                    for (std::wsregex_iterator it(searchText.cbegin(), searchText.cend(), *pattern), end; it != end; ++it)
                    {
                        size_t pos = static_cast<size_t>(it->position(0));
                        size_t length = static_cast<size_t>(it->length(0));
                        if (!IsWholeWord(searchText, pos, length))
                        {
                            continue;
                        }
                        result.append(searchText, last, pos - last);
                        result += it->format(replacement);
                        last = pos + length;
                        ++count;
                    }
                    result.append(searchText, last);
                    result = textfile::NormalizeLineBreaks(result);
                }
            }
            catch (std::regex_error const& e)
            {
                StatusMessageText().Text(L"Can't replace: " + RegexErrorText(e));
                return;
            }
        }
        else
        {
            bool matchCase = IsChecked(MatchCaseCheck());
            std::wstring searchText = matchCase ? text : ToLower(text);
            std::wstring searchKey = matchCase ? needle : ToLower(needle);
            std::wstring replacement{ ReplaceBox().Text() };
            size_t last = 0;
            for (size_t pos; (pos = FindText(searchText, searchKey, last, true, wholeWord)) != std::wstring::npos; last = pos + searchKey.size())
            {
                result.append(text, last, pos - last);
                result += replacement;
                ++count;
            }
            result.append(text, last);
        }

        if (count == 0)
        {
            StatusMessageText().Text(std::format(L"Cannot find \"{}\"", needle));
            return;
        }

        // Replace via the selection so the whole operation is a single undo step. The new text all takes
        // one format, so the whole document is recoloured. Its own undo step, as for Replace.
        UpdateHighlighting(doc, false);
        doc->StartNewUndoRecord = true;
        Select(doc->Editor, 0, static_cast<int>(text.size()));
        doc->Editor.Document().Selection().SetText(TextSetOptions::None, result);
        Select(doc->Editor, 0, 0);
        UpdateHighlighting(doc, true);
        doc->StartNewUndoRecord = true;
        StatusMessageText().Text(std::format(L"Replaced {} occurrence{}", count, count == 1 ? L"" : L"s"));
    }

    void MainWindow::FindBox_KeyDown(IInspectable const&, KeyRoutedEventArgs const& e)
    {
        if (e.Key() == VirtualKey::Enter)
        {
            FindNext(!IsKeyDown(VK_SHIFT));
            e.Handled(true);
        }
    }

    void MainWindow::FindBox_TextChanged(IInspectable const&, TextChangedEventArgs const&)
    {
        // Incremental search: each change to the search text finds it again from where the search started (see
        // m_incrementalStart), so typing more narrows the match and deleting goes back to an earlier one. Only for
        // typing in the box, not when Find or Ctrl+F3 fills it in.
        if (FindBox().FocusState() != FocusState::Unfocused)
        {
            IncrementalSearch();
        }
        ScheduleOverlayUpdate(); // the highlighted matches
    }

    // With Incremental ticked, finds the search text again from where the search started, selecting the match
    // without moving focus.
    void MainWindow::IncrementalSearch()
    {
        auto doc = CurrentDocument();
        if (!doc || !IsChecked(IncrementalCheck()))
        {
            return;
        }
        int start = std::clamp(m_incrementalStart, 0, static_cast<int>(EditorText(doc->Editor).size()));
        if (FindBox().Text().empty())
        {
            SelectAndReveal(doc->Editor, doc->ScrollViewer, start, 0); // back where the search started
            StatusMessageText().Text(L"");
            return;
        }
        Select(doc->Editor, start, 0); // so a match starting right there is found
        FindNext(true, true);
    }

    void MainWindow::FindPanel_PreviewKeyDown(IInspectable const&, KeyRoutedEventArgs const& e)
    {
        // Alt+C, Alt+O, Alt+R, Alt+W, Alt+I and Alt+H toggle the find options while focus is anywhere in the find panel.
        if (!IsKeyDown(VK_MENU) || IsKeyDown(VK_CONTROL) || IsKeyDown(VK_SHIFT))
        {
            return;
        }
        Primitives::ToggleButton option{ nullptr };
        switch (e.Key())
        {
        case VirtualKey::C: option = MatchCaseCheck(); break;
        case VirtualKey::O: option = WholeWordCheck(); break;
        case VirtualKey::R: option = RegexCheck(); break;
        case VirtualKey::W: option = WrapAroundCheck(); break;
        case VirtualKey::I: option = IncrementalCheck(); break;
        case VirtualKey::H: option = HighlightAllCheck(); break;
        default: return;
        }
        option.IsChecked(!IsChecked(option));
        FindOption_Click(option, RoutedEventArgs{});
        e.Handled(true);
    }

    void MainWindow::ReplaceBox_KeyDown(IInspectable const&, KeyRoutedEventArgs const& e)
    {
        if (e.Key() == VirtualKey::Enter)
        {
            ReplaceOne();
            e.Handled(true);
        }
    }
}
