#include "pch.h"
#include "MainWindowHelpers.h"

// The overlay drawn over the editor: find matches, visible whitespace, trailing whitespace, invisible characters and wrap markers.
namespace winrt::RadPad::implementation
{
    namespace
    {
        // The text on screen, as [start, end): from the first row in view to the end of the last (see
        // FirstVisibleRow). Empty if RichEdit can't say where the rows are.
        std::optional<std::pair<int, int>> VisibleText(RichEditTextDocument const& document, int length, ScrollViewer const& viewer, double height)
        {
            auto row = FirstVisibleRow(document, length, viewer);
            if (!row)
            {
                return std::nullopt;
            }
            int start = row.StartPosition();
            int end = start;
            for (int count = 0; count < 1000; ++count)
            {
                if (CharRectInView(document, row.StartPosition(), length, viewer).Y >= height)
                {
                    break;
                }
                row.Expand(TextRangeUnit::Line);
                end = row.EndPosition();
                if (end <= row.StartPosition() || end >= length)
                {
                    break;
                }
                row.SetRange(end, end);
            }
            return std::pair{ start, std::min(end, length) };
        }
    }

    void MainWindow::UpdateWhitespaceAvailability()
    {
        // Markers are placed by column, which needs a monospaced font and unwrapped lines (in the current tab).
        auto doc = CurrentDocument();
        bool available = m_fontMonospaced && !(doc && doc->Settings.WordWrap);
        ShowWhitespaceItem().IsEnabled(available);
        ToolTipService::SetToolTip(ShowWhitespaceItem(), available ? nullptr : box_value(L"Needs a monospaced font with word wrap off"));
        UpdateEditorOverlay();
    }

    void MainWindow::UpdateEditorOverlay()
    {
        auto overlay = EditorOverlay();
        overlay.Children().Clear();

        auto doc = CurrentDocument();
        if (!doc || !doc->ScrollViewer)
        {
            return;
        }
        auto viewer = doc->ScrollViewer;
        auto presenter = FindDescendant<ScrollContentPresenter>(viewer);
        if (!presenter || presenter.ActualHeight() <= 0)
        {
            return;
        }

        // Clip to the text area; the wrap markers widen it to include the right padding.
        auto origin = presenter.TransformToVisual(overlay).TransformPoint({ 0, 0 });
        RectangleGeometry clip;
        clip.Rect({ origin.X, origin.Y, static_cast<float>(presenter.ActualWidth()), static_cast<float>(presenter.ActualHeight()) });
        overlay.Clip(clip);

        DrawFindMatches(doc, presenter); // first, so markers are drawn over them
        if (doc->Settings.HighlightTrailingWhitespace)
        {
            DrawTrailingWhitespace(doc, presenter); // before the markers, so they're drawn over it
        }
        if (m_showInvisibleCharacters)
        {
            DrawInvisibleCharacters(doc, presenter);
        }
        if (doc->Settings.WordWrap)
        {
            DrawWrapMarkers(doc, presenter);
            return;
        }
        if (!doc->Settings.ShowWhitespace || !m_fontMonospaced)
        {
            return;
        }

        // Every line is the same height and, in a monospaced font, every character the same width, so
        // a character's position follows from its line and column.
        auto text = EditorText(doc->Editor);
        int lineCount = LineCount(text);
        // When the text is taller than the view, the scroll extent is exactly its height. Otherwise the
        // extent is just the view's height, so ask RichEdit where the first and last lines are instead.
        // (Its rectangles are rounded, so a span of lines is more accurate than one line's height.)
        double lineHeight = viewer.ExtentHeight() / lineCount;
        if (viewer.ExtentHeight() <= viewer.ViewportHeight() + 0.5)
        {
            try
            {
                auto document = doc->Editor.Document();
                Windows::Foundation::Rect first{};
                Windows::Foundation::Rect last{};
                int hit = 0;
                document.GetRange(0, 1).GetRect(PointOptions::ClientCoordinates, first, hit);
                int lastLineStart = IndexOfLine(text, lineCount);
                document.GetRange(lastLineStart, lastLineStart + 1).GetRect(PointOptions::ClientCoordinates, last, hit);
                lineHeight = lineCount > 1 && last.Y > first.Y ? (last.Y - first.Y) / (lineCount - 1.0) : first.Height;
            }
            catch (hresult_error const&)
            {
            }
        }
        double charWidth = m_spaceAdvance * m_fontPoints * 96.0 / 72.0 * doc->Settings.Zoom / 100.0;
        double tabWidth = doc->Editor.Document().DefaultTabStop() * 96.0 / 72.0;
        if (lineHeight <= 0 || charWidth <= 0)
        {
            return;
        }
        if (tabWidth <= 0)
        {
            tabWidth = charWidth * 8;
        }

        // The text is laid out from the viewport's top-left corner (origin), less the scroll offset.
        double width = presenter.ActualWidth();
        double height = presenter.ActualHeight();
        double scrollX = viewer.HorizontalOffset();
        double scrollY = viewer.VerticalOffset();
        auto point = [&](double x, double y)
        {
            return Point{ static_cast<float>(origin.X + x - scrollX), static_cast<float>(origin.Y + y - scrollY) };
        };

        GeometryGroup shapes;
        auto line = [&](Point from, Point to)
        {
            LineGeometry geometry;
            geometry.StartPoint(from);
            geometry.EndPoint(to);
            shapes.Children().Append(geometry);
        };
        auto dotRadius = static_cast<float>(std::max(1.0, charWidth * 0.1));
        double arrowHead = charWidth * 0.3;

        int firstLine = static_cast<int>(scrollY / lineHeight);
        int lastLine = std::min(lineCount - 1, static_cast<int>((scrollY + height) / lineHeight) + 1);
        auto i = static_cast<size_t>(IndexOfLine(text, firstLine + 1));
        for (int lineIndex = firstLine; lineIndex <= lastLine && i <= text.size(); ++lineIndex, ++i)
        {
            double y = (lineIndex + 0.5) * lineHeight;
            double x = 0;
            for (; i < text.size() && text[i] != L'\r'; ++i)
            {
                wchar_t c = text[i];
                bool visible = x + tabWidth > scrollX && x < scrollX + width;
                if (c == L'\t')
                {
                    // A tab runs to the next tab stop: an arrow across that width.
                    double next = (std::floor(x / tabWidth + 1e-3) + 1) * tabWidth;
                    if (visible)
                    {
                        double end = next - charWidth * 0.2;
                        line(point(x + charWidth * 0.2, y), point(end, y));
                        line(point(end - arrowHead, y - arrowHead), point(end, y));
                        line(point(end - arrowHead, y + arrowHead), point(end, y));
                    }
                    x = next;
                    continue;
                }
                if (c == L' ' && visible)
                {
                    EllipseGeometry geometry;
                    geometry.Center(point(x + charWidth / 2, y));
                    geometry.RadiusX(dotRadius);
                    geometry.RadiusY(dotRadius);
                    shapes.Children().Append(geometry);
                }
                if (!IS_LOW_SURROGATE(c))
                {
                    x += charWidth;
                }
            }
        }

        Windows::UI::Color color{ 0x80, 0x80, 0x80, 0x80 };
        SolidColorBrush brush{ color };
        Shapes::Path path;
        path.Data(shapes);
        path.Fill(brush);
        path.Stroke(brush);
        path.StrokeThickness(1);
        overlay.Children().Append(path);
    }

    void MainWindow::ScheduleOverlayUpdate()
    {
        // Once per batch of changes, after layout has caught up with them.
        if (std::exchange(m_overlayUpdatePending, true))
        {
            return;
        }
        DispatcherQueue().TryEnqueue(Microsoft::UI::Dispatching::DispatcherQueuePriority::Low, [this, strong = get_strong()]
        {
            m_overlayUpdatePending = false;
            UpdateEditorOverlay();
        });
    }

    void MainWindow::DrawTrailingWhitespace(std::shared_ptr<Document> const& doc, ScrollContentPresenter const& presenter)
    {
        // Shades spaces and tabs at the ends of lines on screen. Whitespace ending at the caret is left alone,
        // so typing a space before the next word doesn't flash.
        auto overlay = EditorOverlay();
        auto viewer = doc->ScrollViewer;
        auto document = doc->Editor.Document();
        auto text = EditorText(doc->Editor);
        auto length = static_cast<int>(text.size());
        try
        {
            auto row = FirstVisibleRow(document, length, viewer);
            if (!row)
            {
                return;
            }
            auto selection = document.Selection();
            int caret = selection.Length() == 0 ? selection.StartPosition() : -1;
            auto origin = presenter.TransformToVisual(overlay).TransformPoint({ 0, 0 });
            double height = presenter.ActualHeight();

            GeometryGroup shapes;
            auto addRect = [&](Windows::Foundation::Rect const& rect)
            {
                RectangleGeometry geometry;
                geometry.Rect({ origin.X + rect.X, origin.Y + rect.Y, rect.Width, rect.Height });
                shapes.Children().Append(geometry);
            };

            // Each line from the one holding the first row in view, until a line starts below the view.
            size_t lineStart = text.find_last_of(L'\r', row.StartPosition() == 0 ? 0 : row.StartPosition() - 1);
            lineStart = lineStart == std::wstring::npos || row.StartPosition() == 0 ? 0 : lineStart + 1;
            for (int count = 0; count < 1000 && lineStart <= text.size(); ++count)
            {
                if (count > 0 && CharRectInView(document, static_cast<int>(lineStart), length, viewer).Y >= height)
                {
                    break;
                }
                size_t lineEnd = std::min(text.find(L'\r', lineStart), text.size());
                size_t trailing = lineEnd;
                while (trailing > lineStart && (text[trailing - 1] == L' ' || text[trailing - 1] == L'\t'))
                {
                    --trailing;
                }

                if (trailing < lineEnd && static_cast<int>(lineEnd) != caret)
                {
                    // One rectangle per row: with word wrap, the whitespace can run onto the next row.
                    // Long runs are capped, as each character's position is a separate request.
                    std::optional<Windows::Foundation::Rect> current;
                    for (size_t i = trailing; i < lineEnd && i < trailing + 500; ++i)
                    {
                        auto rect = CharRectInView(document, static_cast<int>(i), length, viewer);
                        if (current && std::abs(rect.Y - current->Y) < 0.5f)
                        {
                            current->Width = rect.X + rect.Width - current->X;
                            continue;
                        }
                        if (current)
                        {
                            addRect(*current);
                        }
                        current = rect;
                    }
                    if (current)
                    {
                        addRect(*current);
                    }
                }

                if (lineEnd >= text.size())
                {
                    break;
                }
                lineStart = lineEnd + 1;
            }

            Shapes::Path path;
            path.Data(shapes);
            path.Fill(SolidColorBrush{ Windows::UI::Color{ 0x50, 0xE0, 0x40, 0x40 } });
            overlay.Children().Append(path);
        }
        catch (hresult_error const&)
        {
            // A convenience; leave it off if RichEdit can't report positions.
        }
    }

    // Every match of the find box's text in text, with the find panel's options, worked out again only when the
    // text, search text or options change, so scrolling doesn't search again. Capped, to keep a search for a common
    // letter in a large file from using a lot of memory; matches past the cap aren't highlighted. A bad regular
    // expression finds nothing (Find next reports the mistake).
    std::vector<std::pair<int, int>> const& MainWindow::FindMatches(std::wstring const& text)
    {
        constexpr size_t MaxMatches = 100000;
        auto& cache = m_findMatches;
        std::wstring needle{ FindBox().Text() };
        bool matchCase = IsChecked(MatchCaseCheck());
        bool wholeWord = IsChecked(WholeWordCheck());
        bool regex = IsChecked(RegexCheck());
        if (cache.Text == text && cache.Needle == needle && cache.MatchCase == matchCase && cache.WholeWord == wholeWord && cache.Regex == regex)
        {
            return cache.Matches;
        }
        cache.Text = text;
        cache.Needle = needle;
        cache.MatchCase = matchCase;
        cache.WholeWord = wholeWord;
        cache.Regex = regex;
        cache.Matches.clear();
        if (needle.empty())
        {
            return cache.Matches;
        }
        if (regex)
        {
            try
            {
                auto flags = matchCase ? std::regex_constants::ECMAScript : std::regex_constants::ECMAScript | std::regex_constants::icase;
                std::wregex pattern{ needle, flags };
                auto searchText = ForRegex(text);
                for (std::wsregex_iterator it(searchText.cbegin(), searchText.cend(), pattern), end; it != end && cache.Matches.size() < MaxMatches; ++it)
                {
                    // An empty match (^, say) has nothing to shade.
                    if (it->length(0) > 0 && (!wholeWord || IsWholeWord(searchText, static_cast<size_t>(it->position(0)), static_cast<size_t>(it->length(0)))))
                    {
                        cache.Matches.emplace_back(static_cast<int>(it->position(0)), static_cast<int>(it->length(0)));
                    }
                }
            }
            catch (std::regex_error const&)
            {
                cache.Matches.clear();
            }
            return cache.Matches;
        }
        std::wstring haystack = matchCase ? text : ToLower(text);
        std::wstring key = matchCase ? needle : ToLower(needle);
        for (size_t pos = FindText(haystack, key, 0, true, wholeWord); pos != std::wstring::npos && cache.Matches.size() < MaxMatches; pos = FindText(haystack, key, pos + key.size(), true, wholeWord))
        {
            cache.Matches.emplace_back(static_cast<int>(pos), static_cast<int>(key.size()));
        }
        return cache.Matches;
    }

    void MainWindow::DrawFindMatches(std::shared_ptr<Document> const& doc, ScrollContentPresenter const& presenter)
    {
        // Highlight all: shades every match of the search text on screen while the find panel is open. The current
        // match is the selection, drawn by the editor as usual.
        if (FindPanel().Visibility() != Visibility::Visible || !IsChecked(HighlightAllCheck()) || FindBox().Text().empty())
        {
            return;
        }
        auto overlay = EditorOverlay();
        auto viewer = doc->ScrollViewer;
        auto document = doc->Editor.Document();
        auto text = EditorText(doc->Editor);
        auto length = static_cast<int>(text.size());
        auto const& matches = FindMatches(text);
        if (matches.empty())
        {
            return;
        }
        try
        {
            auto visible = VisibleText(document, length, viewer, presenter.ActualHeight());
            if (!visible)
            {
                return;
            }
            auto [visibleStart, visibleEnd] = *visible;

            auto origin = presenter.TransformToVisual(overlay).TransformPoint({ 0, 0 });
            GeometryGroup shapes;
            auto addRect = [&](Windows::Foundation::Rect const& rect)
            {
                RectangleGeometry geometry;
                geometry.Rect({ origin.X + rect.X, origin.Y + rect.Y, rect.Width, rect.Height });
                shapes.Children().Append(geometry);
            };

            // The first match ending after the start of the view, then each one until a match starts past its end.
            auto it = std::lower_bound(matches.begin(), matches.end(), visibleStart, [](auto const& match, int position) { return match.first + match.second <= position; });
            for (int drawn = 0; it != matches.end() && it->first < visibleEnd && drawn < 2000; ++it, ++drawn)
            {
                int start = it->first;
                int end = std::min(it->first + it->second, length);
                auto first = CharRectInView(document, start, length, viewer);
                auto last = CharRectInView(document, end - 1, length, viewer);
                if (std::abs(first.Y - last.Y) < 0.5f && last.X >= first.X)
                {
                    addRect({ first.X, first.Y, last.X + last.Width - first.X, first.Height }); // on one row
                    continue;
                }
                // Across rows (a wrapped line, or a regular expression matching a line break): one rectangle per
                // row. Long matches are capped, as each character's position is a separate request.
                std::optional<Windows::Foundation::Rect> current;
                for (int i = start; i < end && i < start + 500; ++i)
                {
                    if (text[i] == L'\r')
                    {
                        continue;
                    }
                    auto rect = CharRectInView(document, i, length, viewer);
                    if (current && std::abs(rect.Y - current->Y) < 0.5f)
                    {
                        current->Width = rect.X + rect.Width - current->X;
                        continue;
                    }
                    if (current)
                    {
                        addRect(*current);
                    }
                    current = rect;
                }
                if (current)
                {
                    addRect(*current);
                }
            }

            Shapes::Path path;
            path.Data(shapes);
            path.Fill(SolidColorBrush{ Windows::UI::Color{ 0x60, 0xF0, 0xC0, 0x20 } }); // translucent amber, for light and dark themes
            overlay.Children().Append(path);
        }
        catch (hresult_error const&)
        {
            // A convenience; leave it off if RichEdit can't report positions.
        }
    }

    void MainWindow::DrawInvisibleCharacters(std::shared_ptr<Document> const& doc, ScrollContentPresenter const& presenter)
    {
        // Marks characters on screen that would otherwise show as nothing, or as an empty box, or as an ordinary
        // space (see InvisibleCharacterName). Each is placed where RichEdit puts it, so this works with any font
        // and with word wrap:
        //  - a control character with room for it is a filled box with its Unicode control picture (U+241B for ESC);
        //  - anything else with room for it (a non-breaking space, say) is an outlined box;
        //  - a character with no width (a zero-width space, a direction mark) is a thin bar between its neighbours.
        // The status bar names the character after the caret (UpdateCaretPosition).
        // In a language coloured by ANSI escape codes (Log), ESC starts each code, which is dimmed instead.
        bool ansi = syntax::UsesAnsiColors(doc->Language);
        auto marked = [ansi](wchar_t c) { return !InvisibleCharacterName(c).empty() && !(ansi && c == L'\x1B'); };
        auto text = EditorText(doc->Editor);
        if (std::none_of(text.begin(), text.end(), marked))
        {
            return; // the usual case, without asking RichEdit about rows
        }
        auto overlay = EditorOverlay();
        auto viewer = doc->ScrollViewer;
        auto document = doc->Editor.Document();
        auto length = static_cast<int>(text.size());
        try
        {
            double width = presenter.ActualWidth();
            double height = presenter.ActualHeight();
            auto visible = VisibleText(document, length, viewer, height);
            if (!visible)
            {
                return;
            }
            auto origin = presenter.TransformToVisual(overlay).TransformPoint({ 0, 0 });

            GeometryGroup filled;
            GeometryGroup outlined;
            auto rectangle = [](GeometryGroup& group, double x, double y, double w, double h)
            {
                RectangleGeometry geometry;
                geometry.Rect({ static_cast<float>(x), static_cast<float>(y), static_cast<float>(w), static_cast<float>(h) });
                group.Children().Append(geometry);
            };
            // Translucent red, as for trailing whitespace but stronger, to cover whatever RichEdit draws there.
            Windows::UI::Color color{ 0xD0, 0xC8, 0x30, 0x30 };
            std::vector<TextBlock> labels;

            for (int i = visible->first, drawn = 0; i < visible->second && drawn < 2000; ++i)
            {
                wchar_t c = text[i];
                if (!marked(c))
                {
                    continue;
                }
                auto rect = CharRectInView(document, i, length, viewer);
                if (rect.Height <= 0 || rect.Y >= height || rect.Y + rect.Height <= 0 || rect.X > width || rect.X + rect.Width < 0)
                {
                    continue;
                }
                ++drawn;
                double x = origin.X + rect.X;
                double y = origin.Y + rect.Y;
                if (rect.Width < 3)
                {
                    rectangle(filled, x - 1, y + 1, 2, rect.Height - 2);
                    continue;
                }
                if (!IsControlCharacter(c))
                {
                    rectangle(outlined, x + 1.5, y + 1.5, rect.Width - 3, rect.Height - 3);
                    continue;
                }
                rectangle(filled, x + 0.5, y + 1, rect.Width - 1, rect.Height - 2);
                // The control pictures are U+2400 to U+241F for C0 and U+2421 for DEL; C1 has none.
                if (c < 0x20 || c == 0x7F)
                {
                    TextBlock label;
                    label.Text(hstring{ std::wstring(1, c == 0x7F ? L'\x2421' : static_cast<wchar_t>(0x2400 + c)) });
                    label.FontFamily(Media::FontFamily{ L"Segoe UI Symbol" });
                    label.FontSize(std::max(1.0, std::min(rect.Height * 0.7, rect.Width * 1.3)));
                    label.Foreground(SolidColorBrush{ Windows::UI::Colors::White() });
                    label.Width(rect.Width);
                    label.Height(rect.Height);
                    label.TextAlignment(TextAlignment::Center);
                    label.VerticalAlignment(VerticalAlignment::Center);
                    label.LineHeight(rect.Height);
                    label.LineStackingStrategy(LineStackingStrategy::BlockLineHeight);
                    Canvas::SetLeft(label, x);
                    Canvas::SetTop(label, y);
                    labels.push_back(label);
                }
            }

            Shapes::Path fill;
            fill.Data(filled);
            fill.Fill(SolidColorBrush{ color });
            overlay.Children().Append(fill);
            Shapes::Path outline;
            outline.Data(outlined);
            outline.Stroke(SolidColorBrush{ color });
            outline.StrokeThickness(1);
            overlay.Children().Append(outline);
            for (auto const& label : labels)
            {
                overlay.Children().Append(label);
            }
        }
        catch (hresult_error const&)
        {
            // A convenience; leave it off if RichEdit can't report positions.
        }
    }

    void MainWindow::DrawWrapMarkers(std::shared_ptr<Document> const& doc, ScrollContentPresenter const& presenter)
    {
        // Marks each display row that continues on the next row with a ↵ in the editor's right padding.
        // RichEdit's Line unit is a display row, so a row whose range doesn't end with a line break has wrapped.
        // Only rows on screen are examined (see FirstVisibleRow).
        auto overlay = EditorOverlay();
        auto viewer = doc->ScrollViewer;
        auto document = doc->Editor.Document();
        auto text = EditorText(doc->Editor);
        auto length = static_cast<int>(text.size());
        if (length == 0 || viewer.ExtentHeight() <= 0)
        {
            return;
        }

        try
        {
            double height = presenter.ActualHeight();
            auto row = FirstVisibleRow(document, length, viewer);
            if (!row)
            {
                return;
            }

            auto origin = presenter.TransformToVisual(overlay).TransformPoint({ 0, 0 });
            double width = presenter.ActualWidth();
            double rightPadding = doc->Editor.Padding().Right;

            // The markers sit in the right padding, just left of the vertical scrollbar, which is drawn over
            // the padding and widens when the pointer is over it.
            double markerRight = origin.X + width + rightPadding - 2;
            if (auto bar = FindVerticalScrollBar(viewer); bar && bar.Visibility() == Visibility::Visible && bar.ActualWidth() > 0)
            {
                markerRight = std::min(markerRight, static_cast<double>(bar.TransformToVisual(overlay).TransformPoint({ 0, 0 }).X) - 2);
            }

            // The clip includes the padding.
            RectangleGeometry clip;
            clip.Rect({ origin.X, origin.Y, static_cast<float>(width + rightPadding), static_cast<float>(height) });
            overlay.Clip(clip);

            GeometryGroup shapes;
            auto line = [&](double x1, double y1, double x2, double y2)
            {
                LineGeometry geometry;
                geometry.StartPoint({ static_cast<float>(x1), static_cast<float>(y1) });
                geometry.EndPoint({ static_cast<float>(x2), static_cast<float>(y2) });
                shapes.Children().Append(geometry);
            };

            for (int count = 0; count < 1000; ++count)
            {
                auto rect = CharRectInView(document, row.StartPosition(), length, viewer);
                if (rect.Y >= height)
                {
                    break;
                }
                row.Expand(TextRangeUnit::Line);
                int end = row.EndPosition();
                if (end <= row.StartPosition() || end >= length)
                {
                    break; // the last row
                }
                if (text[end - 1] != L'\r')
                {
                    // ↵: down from the top right, then left to an arrowhead.
                    double size = std::clamp(rect.Height * 0.5, 4.0, WrapMarkerWidth - 4);
                    double right = markerRight;
                    double left = right - size;
                    double y = origin.Y + rect.Y + rect.Height / 2;
                    double bottom = y + size / 4;
                    double head = size / 3;
                    line(right, y - size / 2, right, bottom);
                    line(right, bottom, left, bottom);
                    line(left, bottom, left + head, bottom - head);
                    line(left, bottom, left + head, bottom + head);
                }
                row.SetRange(end, end);
            }

            Windows::UI::Color color{ 0x80, 0x80, 0x80, 0x80 };
            Shapes::Path path;
            path.Data(shapes);
            path.Stroke(SolidColorBrush{ color });
            path.StrokeThickness(1);
            overlay.Children().Append(path);
        }
        catch (hresult_error const&)
        {
            // Markers are a convenience; leave them off if RichEdit can't report the rows.
        }
    }
}
