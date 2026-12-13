#include "pch.h"
#include "SyntaxInternal.h"

// Line-based formats: batch files, INI and similar key = value files, and text coloured by ANSI escape codes.
namespace syntax::detail
{
    namespace
    {
        void ClassifyBatchLine(Scanner const& s, WordSet const& keywords, size_t i, size_t lineEnd)
        {
            auto const text = s.Text;
            while (i < lineEnd)
            {
                wchar_t c = text[i];
                if (c == L'"')
                {
                    size_t close = text.find(L'"', i + 1);
                    size_t end = close == npos || close >= lineEnd ? lineEnd : close + 1;
                    s.Fill(i, end, TokenKind::String);
                    i = end;
                    continue;
                }
                if (c == L'%')
                {
                    size_t end = 0;
                    wchar_t next = s.At(i + 1);
                    if (next == L'%')
                    {
                        end = std::min(i + 3, lineEnd); // %%i loop variable
                    }
                    else if (IsDigit(next) || next == L'*')
                    {
                        end = i + 2; // %1 argument
                    }
                    else if (next == L'~')
                    {
                        size_t j = i + 2; // %~dp0
                        while (j < lineEnd && std::iswalpha(text[j]))
                        {
                            ++j;
                        }
                        if (j < lineEnd && IsDigit(text[j]))
                        {
                            end = j + 1;
                        }
                    }
                    else
                    {
                        size_t close = text.find(L'%', i + 1); // %name%
                        if (close != npos && close < lineEnd && close > i + 1)
                        {
                            end = close + 1;
                        }
                    }
                    if (end)
                    {
                        s.Fill(i, end, TokenKind::Variable);
                        i = end;
                        continue;
                    }
                }
                if (c == L'!')
                {
                    size_t close = text.find(L'!', i + 1); // !name! with delayed expansion
                    if (close != npos && close < lineEnd && close > i + 1 && text.substr(i + 1, close - i - 1).find_first_of(L" \t") == npos)
                    {
                        s.Fill(i, close + 1, TokenKind::Variable);
                        i = close + 1;
                        continue;
                    }
                }
                if (IsIdentStart(c))
                {
                    size_t j = i;
                    while (j < lineEnd && IsIdentChar(text[j]))
                    {
                        ++j;
                    }
                    if (keywords.contains(Lower(text.substr(i, j - i))))
                    {
                        s.Fill(i, j, TokenKind::Keyword);
                    }
                    i = j;
                    continue;
                }
                ++i;
            }
        }
    }

    // -----------------------------------------------------------------------------------------
    // Batch files
    // -----------------------------------------------------------------------------------------

    void ClassifyBatch(Scanner const& s, LanguageDefinition const& lang)
    {
        auto const text = s.Text;
        size_t i = 0;
        while (i < text.size())
        {
            size_t lineEnd = s.LineEnd(i);
            size_t j = i;
            while (j < lineEnd && (IsBlank(text[j]) || text[j] == L'@'))
            {
                if (text[j] == L'@')
                {
                    s.Fill(j, j + 1, TokenKind::Preprocessor);
                }
                ++j;
            }

            std::wstring first = Lower(text.substr(j, std::min<size_t>(4, lineEnd - j)));
            if (s.StartsWith(j, L"::") || (first.starts_with(L"rem") && (first.size() == 3 || IsBlank(first[3]))))
            {
                s.Fill(j, lineEnd, TokenKind::Comment);
            }
            else if (s.At(j) == L':')
            {
                s.Fill(j, lineEnd, TokenKind::Tag); // label
            }
            else
            {
                ClassifyBatchLine(s, lang.Keywords, j, lineEnd);
            }
            i = lineEnd + 1;
        }
    }

    // -----------------------------------------------------------------------------------------
    // INI and similar key = value files
    // -----------------------------------------------------------------------------------------

    void ClassifyIni(Scanner const& s)
    {
        auto const text = s.Text;
        size_t i = 0;
        while (i < text.size())
        {
            size_t lineEnd = s.LineEnd(i);
            size_t j = i;
            while (j < lineEnd && IsBlank(text[j]))
            {
                ++j;
            }
            if (j < lineEnd)
            {
                wchar_t c = text[j];
                if (c == L';' || c == L'#')
                {
                    s.Fill(j, lineEnd, TokenKind::Comment);
                }
                else if (c == L'[')
                {
                    size_t close = text.find(L']', j);
                    s.Fill(j, close != npos && close < lineEnd ? close + 1 : lineEnd, TokenKind::Tag);
                }
                else if (size_t equals = text.find(L'=', j); equals != npos && equals < lineEnd)
                {
                    size_t keyEnd = equals;
                    while (keyEnd > j && IsBlank(text[keyEnd - 1]))
                    {
                        --keyEnd;
                    }
                    s.Fill(j, keyEnd, TokenKind::Property);
                }
            }
            i = lineEnd + 1;
        }
    }

    // -----------------------------------------------------------------------------------------
    // ANSI escape codes, as in the output of programs written for a terminal
    // -----------------------------------------------------------------------------------------

    namespace
    {
        constexpr wchar_t Esc = L'\x1B';

        // The 16 colours as xterm draws them, to pick the nearest to a 256-colour or RGB code.
        constexpr uint32_t XtermColors[16] = {
            0x000000, 0xCD0000, 0x00CD00, 0xCDCD00, 0x0000EE, 0xCD00CD, 0x00CDCD, 0xE5E5E5,
            0x7F7F7F, 0xFF0000, 0x00FF00, 0xFFFF00, 0x5C5CFF, 0xFF00FF, 0x00FFFF, 0xFFFFFF };

        int NearestAnsiColor(int r, int g, int b)
        {
            int best = 0;
            int bestDistance = INT_MAX;
            for (int k = 0; k < 16; ++k)
            {
                int dr = r - static_cast<int>(XtermColors[k] >> 16 & 0xFF);
                int dg = g - static_cast<int>(XtermColors[k] >> 8 & 0xFF);
                int db = b - static_cast<int>(XtermColors[k] & 0xFF);
                int distance = dr * dr + dg * dg + db * db;
                if (distance < bestDistance)
                {
                    best = k;
                    bestDistance = distance;
                }
            }
            return best;
        }

        // Colour n of the 256-colour palette, as one of the 16: they come first, then a 6x6x6 cube, then greys.
        int Ansi256Color(int n)
        {
            if (n < 16)
            {
                return n;
            }
            if (n < 232)
            {
                static constexpr int steps[] = { 0, 95, 135, 175, 215, 255 };
                n -= 16;
                return NearestAnsiColor(steps[n / 36], steps[n / 6 % 6], steps[n % 6]);
            }
            int level = 8 + (n - 232) * 10;
            return NearestAnsiColor(level, level, level);
        }

        // Applies the parameters of a Select Graphic Rendition code (ESC [ ... m). Only what changes the text colour
        // is kept.
        void ApplySgr(std::wstring_view parameters, AnsiState& state)
        {
            int& color = state.Color;
            bool& bold = state.Bold;
            std::vector<int> values{ 0 };
            for (wchar_t c : parameters)
            {
                if (c == L';' || c == L':')
                {
                    values.push_back(0);
                }
                else if (IsDigit(c))
                {
                    values.back() = std::min(values.back() * 10 + (c - L'0'), 99999);
                }
            }
            for (size_t k = 0; k < values.size(); ++k)
            {
                int p = values[k];
                if (p == 0)
                {
                    color = -1;
                    bold = false;
                }
                else if (p == 1)
                {
                    bold = true;
                }
                else if (p == 22)
                {
                    bold = false;
                }
                else if (p >= 30 && p <= 37)
                {
                    color = p - 30;
                }
                else if (p == 39)
                {
                    color = -1;
                }
                else if (p >= 90 && p <= 97)
                {
                    color = p - 90 + 8;
                }
                else if (p == 38 || p == 48)
                {
                    // 38;5;n and 38;2;r;g;b set the text colour; 48 the background, which is skipped over.
                    bool foreground = p == 38;
                    if (k + 2 < values.size() && values[k + 1] == 5)
                    {
                        if (foreground)
                        {
                            color = Ansi256Color(std::min(values[k + 2], 255));
                        }
                        k += 2;
                    }
                    else if (k + 4 < values.size() && values[k + 1] == 2)
                    {
                        if (foreground)
                        {
                            color = NearestAnsiColor(std::min(values[k + 2], 255), std::min(values[k + 3], 255), std::min(values[k + 4], 255));
                        }
                        k += 4;
                    }
                }
            }
        }
    }

    void ClassifyAnsi(Scanner const& s)
    {
        // The escape codes themselves are dimmed (the comment colour), and the text after a colour code takes its
        // colour until another code changes it, across lines, as in a terminal. (See ScanAnsiCode.)
        auto const text = s.Text;
        AnsiState state;
        size_t i = 0;
        while (i < text.size())
        {
            if (text[i] == Esc)
            {
                size_t end = ScanAnsiCode(text, i, state);
                s.Fill(i, end, TokenKind::Comment);
                i = end;
                continue;
            }
            size_t next = std::min(text.find(Esc, i), text.size());
            if (int shown = state.Shown(); shown >= 0)
            {
                s.Fill(i, next, static_cast<TokenKind>(static_cast<int>(TokenKind::AnsiBlack) + shown));
            }
            i = next;
        }
    }
}

namespace syntax
{
    size_t ScanAnsiCode(std::wstring_view text, size_t i, AnsiState& state, bool* finished)
    {
        using detail::Esc;
        auto at = [&](size_t j) { return j < text.size() ? text[j] : L'\0'; };
        auto inRange = [&](size_t j, wchar_t low, wchar_t high) { return j < text.size() && text[j] >= low && text[j] <= high; };
        // Cut short: by the end of the text, it may yet be finished; by anything else, it never will be.
        auto stop = [&](size_t j)
        {
            if (finished)
            {
                *finished = j < text.size();
            }
            return j;
        };
        auto done = [&](size_t end)
        {
            if (finished)
            {
                *finished = true;
            }
            return end;
        };

        wchar_t introducer = at(i + 1);
        if (introducer == L'[')
        {
            // Control Sequence: parameters, then intermediates, then the final character (m for colours).
            size_t j = i + 2;
            while (inRange(j, 0x30, 0x3F))
            {
                ++j;
            }
            size_t parametersEnd = j;
            while (inRange(j, 0x20, 0x2F))
            {
                ++j;
            }
            if (!inRange(j, 0x40, 0x7E))
            {
                return stop(j);
            }
            if (text[j] == L'm' && j == parametersEnd)
            {
                detail::ApplySgr(text.substr(i + 2, parametersEnd - (i + 2)), state);
            }
            return done(j + 1);
        }
        if (introducer == L']')
        {
            // Operating System Command, such as a window title or a hyperlink: up to BEL or ESC \.
            size_t j = i + 2;
            while (j < text.size() && text[j] != L'\a' && text[j] != L'\r' && text[j] != Esc)
            {
                ++j;
            }
            if (at(j) == L'\a')
            {
                return done(j + 1);
            }
            if (at(j) == Esc && j + 1 == text.size())
            {
                return stop(text.size()); // the ESC of ESC \, with the \ still to come
            }
            return at(j) == Esc && at(j + 1) == L'\\' ? done(j + 2) : stop(j);
        }
        // Any other: intermediates, then one final character, such as ESC ( B or ESC 7.
        size_t j = i + 1;
        while (inRange(j, 0x20, 0x2F))
        {
            ++j;
        }
        return inRange(j, 0x30, 0x7E) ? done(j + 1) : stop(j);
    }
}
