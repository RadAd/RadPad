#include "pch.h"
#include "Tools.h"
#include "TextFile.h"
#include <filesystem>
#include <winrt/Windows.Data.Json.h>
#include <wincodec.h>
#include <atomic>
#include <regex>
#include <thread>

using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValueType;

namespace tools
{
    namespace
    {
        [[noreturn]] void Invalid(std::wstring const& message)
        {
            throw winrt::hresult_invalid_argument(message);
        }

        std::wstring ReadString(JsonObject const& json, wchar_t const* key, bool required)
        {
            if (!json.HasKey(key))
            {
                if (required)
                {
                    Invalid(std::wstring(L"\"") + key + L"\" is required");
                }
                return {};
            }
            auto value = json.GetNamedValue(key);
            if (value.ValueType() != JsonValueType::String || (required && value.GetString().empty()))
            {
                Invalid(std::wstring(L"\"") + key + L"\" must be " + (required ? L"a non-empty string" : L"a string"));
            }
            return std::wstring{ value.GetString() };
        }

        // "E756", "U+E756" or "0xE756" (a character code in hex), or the character itself.
        std::wstring ParseGlyph(std::wstring const& text)
        {
            if (text.empty() || text.size() == 1 || (text.size() == 2 && IS_HIGH_SURROGATE(text[0])))
            {
                return text;
            }
            std::wstring_view digits{ text };
            for (std::wstring_view prefix : { L"U+", L"u+", L"0x", L"0X" })
            {
                if (digits.starts_with(prefix))
                {
                    digits.remove_prefix(prefix.size());
                }
            }
            std::wstring hex{ digits };
            wchar_t* end = nullptr;
            unsigned long code = wcstoul(hex.c_str(), &end, 16);
            if (hex.empty() || end != hex.c_str() + hex.size() || code == 0 || code > 0x10FFFF)
            {
                Invalid(L"\"glyph\" must be a character code like \"E756\"");
            }
            if (code < 0x10000)
            {
                return std::wstring(1, static_cast<wchar_t>(code));
            }
            code -= 0x10000;
            return { static_cast<wchar_t>(0xD800 + (code >> 10)), static_cast<wchar_t>(0xDC00 + (code & 0x3FF)) };
        }

        std::wstring ExpandEnvironment(std::wstring const& text)
        {
            std::wstring result(32768, L'\0');
            DWORD length = ExpandEnvironmentStringsW(text.c_str(), result.data(), static_cast<DWORD>(result.size()));
            if (length == 0 || length > result.size())
            {
                return text;
            }
            result.resize(length - 1);
            return result;
        }

        bool NamesEqual(std::wstring_view a, std::wstring_view b)
        {
            return CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(), static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
        }

        // The file a command runs, found as Windows would: a path (relative to directory, if given), or a name
        // (with or without its extension) in directory, on the PATH or registered under App Paths. Empty if
        // it can't be found.
        std::wstring FindProgramFile(std::wstring const& command, std::wstring const& directory = {})
        {
            std::wstring name = ExpandEnvironment(command);
            if (name.size() >= 2 && name.front() == L'"' && name.back() == L'"')
            {
                name = name.substr(1, name.size() - 2);
            }
            if (name.empty())
            {
                return {};
            }
            std::error_code error;
            wchar_t buffer[MAX_PATH]{};
            bool hasPath = name.find_first_of(L"\\/:") != std::wstring::npos;
            bool hasExtension = std::filesystem::path{ name }.has_extension();
            std::filesystem::path relative{ name };
            for (wchar_t const* extension : { L"", L".exe", L".com", L".cmd", L".bat" })
            {
                if ((*extension == 0) != hasExtension)
                {
                    continue;
                }
                std::wstring withExtension = name + extension;
                if (!directory.empty() && relative.is_relative())
                {
                    auto inDirectory = std::filesystem::path{ directory } / withExtension;
                    if (std::filesystem::is_regular_file(inDirectory, error))
                    {
                        return inDirectory.lexically_normal().wstring();
                    }
                }
                if (hasPath)
                {
                    if (std::filesystem::is_regular_file(withExtension, error))
                    {
                        return withExtension;
                    }
                }
                else if (SearchPathW(nullptr, name.c_str(), *extension ? extension : nullptr, MAX_PATH, buffer, nullptr))
                {
                    return buffer;
                }
            }
            if (!hasPath)
            {
                std::wstring key = L"Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\" + name + (hasExtension ? L"" : L".exe");
                for (HKEY root : { HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE })
                {
                    DWORD size = sizeof(buffer);
                    if (RegGetValueW(root, key.c_str(), nullptr, RRF_RT_REG_SZ, nullptr, buffer, &size) == ERROR_SUCCESS)
                    {
                        return ExpandEnvironment(buffer);
                    }
                }
            }
            return {};
        }

        // The file a tool's command runs, for its icon. Empty if it can't be found, or depends on the current file.
        std::wstring FindProgram(std::wstring const& command)
        {
            if (command.empty() || command.find(L"$(") != std::wstring::npos)
            {
                return {};
            }
            std::error_code error;
            std::wstring found = FindProgramFile(command);
            if (found.empty())
            {
                // A path to a document or folder still has an icon.
                std::wstring name = ExpandEnvironment(command);
                if (name.find_first_of(L"\\/:") != std::wstring::npos && std::filesystem::exists(name, error))
                {
                    return name;
                }
                return {};
            }

            // Command-line launchers are often a .cmd in a bin folder beside the app (VS Code's code.cmd
            // beside Code.exe); show the app's icon rather than the batch file's.
            std::filesystem::path path{ found };
            if (NamesEqual(path.extension().native(), L".cmd") || NamesEqual(path.extension().native(), L".bat"))
            {
                auto folder = path.parent_path();
                if (NamesEqual(folder.filename().native(), L"bin"))
                {
                    for (std::filesystem::directory_iterator it{ folder.parent_path(), error }, end; !error && it != end; it.increment(error))
                    {
                        if (NamesEqual(it->path().stem().native(), path.stem().native()) && NamesEqual(it->path().extension().native(), L".exe"))
                        {
                            return it->path().wstring();
                        }
                    }
                }
            }
            return found;
        }

        // Calls found(start, length, prompt) for each $(Prompt), $(Prompt:label), $(Prompt=default) or
        // $(Prompt:label=default) placeholder in text. A default can hold other placeholders, so the
        // prompt ends at the parenthesis matching its own.
        void FindPrompts(std::wstring_view text, std::function<void(size_t, size_t, Prompt)> const& found)
        {
            constexpr std::wstring_view Start = L"$(Prompt";
            size_t next = 0;
            for (size_t at = text.find(Start); at != std::wstring_view::npos; at = text.find(Start, next))
            {
                size_t after = at + Start.size();
                next = at + 1;
                wchar_t kind = after < text.size() ? text[after] : L'\0';
                if (kind != L')' && kind != L':' && kind != L'=')
                {
                    continue; // $(PromptSomething): not a prompt
                }
                size_t end = after;
                for (int depth = 1; end < text.size(); ++end)
                {
                    if (text.substr(end).starts_with(L"$("))
                    {
                        ++depth;
                        ++end;
                    }
                    else if (text[end] == L')' && --depth == 0)
                    {
                        break;
                    }
                }
                if (end >= text.size())
                {
                    continue; // not closed
                }

                // What's between "$(Prompt" and ")": "", ":label", "=default" or ":label=default".
                auto inside = text.substr(after, end - after);
                size_t equals = inside.find(L'=');
                Prompt prompt;
                prompt.Label = inside.starts_with(L':') ? std::wstring{ inside.substr(1, equals == std::wstring_view::npos ? std::wstring_view::npos : equals - 1) } : L"";
                if (prompt.Label.empty())
                {
                    prompt.Label = DefaultPromptLabel;
                }
                if (equals != std::wstring_view::npos)
                {
                    prompt.Default = inside.substr(equals + 1);
                    prompt.HasDefault = true;
                }
                found(at, end + 1 - at, std::move(prompt));
                next = end + 1;
            }
        }

        // text with its $(Prompt...) placeholders taken out, so placeholders in their defaults aren't seen.
        std::wstring WithoutPrompts(std::wstring_view text)
        {
            std::wstring result;
            size_t done = 0;
            FindPrompts(text, [&](size_t start, size_t length, Prompt const&)
            {
                result += text.substr(done, start - done);
                done = start + length;
            });
            return result + std::wstring{ text.substr(done) };
        }

        // With mark, the values put in for placeholders are marked, between these two private-use characters, so
        // that EscapeForCmd can tell them from the text the tool's author wrote.
        constexpr wchar_t ValueStart = L'\uE000';
        constexpr wchar_t ValueEnd = L'\uE001';

        std::wstring Marked(std::wstring_view value, bool mark)
        {
            if (!mark)
            {
                return std::wstring{ value };
            }
            std::wstring result{ ValueStart };
            for (wchar_t c : value)
            {
                if (c != ValueStart && c != ValueEnd)
                {
                    result += c;
                }
            }
            return result + ValueEnd;
        }

        std::wstring Unmarked(std::wstring_view text)
        {
            std::wstring result;
            for (wchar_t c : text)
            {
                if (c != ValueStart && c != ValueEnd)
                {
                    result += c;
                }
            }
            return result;
        }

        // cmd.exe expands %PercentSign% (set in RadPad's environment, which tools get) to "%", and doesn't look at
        // the result again, so a % from a value can't be taken as part of a %variable%.
        constexpr std::wstring_view PercentSignVariable = L"RADPAD_PERCENT_SIGN";

        // A command line with marked values, for cmd.exe /s /c "...", with the values escaped so that cmd takes them
        // as plain text: selected text, typed text or a file name with & | < > in it can't run other commands, or
        // redirect anything. The author's text is left as it is. Where a value is (inside a "quoted" part of the
        // author's text or not) decides how: outside, ^ goes before each character cmd treats specially; inside,
        // only " is special, so the quotes are closed around a ^" and opened again. % is written as a variable
        // that cmd expands to %, either way. cmd ends the command at a line break, so line breaks become spaces.
        std::wstring EscapeForCmd(std::wstring_view text)
        {
            std::wstring result;
            bool quoted = false;
            bool inValue = false;
            for (wchar_t c : text)
            {
                if (c == ValueStart || c == ValueEnd)
                {
                    inValue = c == ValueStart;
                }
                else if (!inValue)
                {
                    quoted ^= c == L'"';
                    result += c;
                }
                else if (c == L'%')
                {
                    result += std::format(L"%{}%", PercentSignVariable);
                }
                else if (c == L'\r' || c == L'\n')
                {
                    result += L' ';
                }
                else if (quoted)
                {
                    result += c == L'"' ? std::wstring_view{ L"\"^\"\"" } : std::wstring_view{ &c, 1 };
                }
                else
                {
                    if (std::wstring_view{ L"&|<>()^\"" }.find(c) != std::wstring_view::npos)
                    {
                        result += L'^';
                    }
                    result += c;
                }
            }
            return result;
        }

        // Arguments with marked values for cmd.exe itself, escaped. Unless told otherwise with /s, cmd removes the quotes
        // around the command after /c or /k in some cases (when it holds & ( ) ^ |, say), which would leave a value
        // the author put in quotes unquoted, with its & unescaped. So that command is put in quotes of its own, with
        // /s, which always removes just those. Should the author have given /s already, the quotes it would remove
        // are taken out first. With turnOffDelayed, /v:off goes first, so a ! in a value can't be expanded.
        std::wstring ForCmdExe(std::wstring const& text, bool turnOffDelayed)
        {
            std::wstring start = turnOffDelayed ? L"/v:off " : L"";
            // The /c or /k, in the author's text, outside quotes, at the start of a word.
            bool inValue = false;
            bool quoted = false;
            bool hasS = false;
            size_t command = std::wstring::npos;
            for (size_t i = 0; i < text.size() && command == std::wstring::npos; ++i)
            {
                wchar_t c = text[i];
                if (c == ValueStart || c == ValueEnd)
                {
                    inValue = c == ValueStart;
                }
                else if (!inValue && c == L'"')
                {
                    quoted = !quoted;
                }
                else if (!inValue && !quoted && c == L'/' && (i == 0 || text[i - 1] == L' ' || text[i - 1] == L'\t') && i + 1 < text.size())
                {
                    wchar_t option = towlower(text[i + 1]);
                    if (option == L'c' || option == L'k')
                    {
                        command = i;
                    }
                    else if (option == L's' && (i + 2 == text.size() || text[i + 2] == L' ' || text[i + 2] == L'\t' || text[i + 2] == L'/'))
                    {
                        hasS = true;
                    }
                }
            }
            if (command == std::wstring::npos)
            {
                return start + EscapeForCmd(text);
            }
            // When the command starts with a quote, cmd removes the first and last quotes, unless (without /s) there
            // are just two, with only an executable's name between them, which has a space and none of &<>()@^|. That's
            // decided here as cmd would for the author's text (values count as plain text), and done here, so the
            // command means what the author meant, with the values safely escaped.
            std::wstring rest = text.substr(command + 2);
            std::vector<size_t> quotes;
            bool special = false;
            inValue = false;
            for (size_t i = 0; i < rest.size(); ++i)
            {
                if (rest[i] == ValueStart || rest[i] == ValueEnd)
                {
                    inValue = rest[i] == ValueStart;
                }
                else if (!inValue && rest[i] == L'"')
                {
                    quotes.push_back(i);
                }
                else if (!inValue && quotes.size() == 1 && std::wstring_view{ L"&<>()@^|" }.find(rest[i]) != std::wstring_view::npos)
                {
                    special = true;
                }
            }
            size_t first = rest.find_first_not_of(L" \t");
            if (first != std::wstring::npos && rest[first] == L'"')
            {
                bool keep = false;
                if (!hasS && quotes.size() == 2)
                {
                    auto name = Unmarked(std::wstring_view{ rest }.substr(quotes[0] + 1, quotes[1] - quotes[0] - 1));
                    wchar_t found[MAX_PATH];
                    DWORD attributes = GetFileAttributesW(name.c_str());
                    keep = !special && name.find_first_of(L" \t") != std::wstring::npos
                        && ((attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY))
                            || SearchPathW(nullptr, name.c_str(), L".exe", MAX_PATH, found, nullptr) != 0);
                }
                if (!keep)
                {
                    rest.erase(quotes.back(), 1);
                    if (quotes.size() > 1)
                    {
                        rest.erase(quotes.front(), 1);
                    }
                }
            }
            return start + EscapeForCmd(text.substr(0, command)) + (hasS ? L"" : L"/s ") + text.substr(command, 2) + L" \"" + EscapeForCmd(rest) + L"\"";
        }

        // Whether the arguments ShellExecute passes to command are read by cmd.exe as a command line: when it's
        // cmd itself ("cmd", "cmd.exe", a path to it, or %ComSpec%), or a batch file, which runs through cmd: one
        // ending .bat or .cmd, or one without an extension that's found, in directory or on the PATH, first as a
        // .bat or .cmd file (by the order of PATHEXT, as cmd looks).
        std::wstring Unquoted(std::wstring command)
        {
            if (command.size() >= 2 && command.front() == L'"' && command.back() == L'"')
            {
                command = command.substr(1, command.size() - 2);
            }
            return command;
        }

        std::wstring Lowercase(std::wstring text)
        {
            std::transform(text.begin(), text.end(), text.begin(), towlower);
            return text;
        }

        // Whether the command is cmd itself: "cmd", "cmd.exe", a path to it, or %ComSpec%.
        bool IsCmd(std::wstring const& command)
        {
            auto name = Lowercase(std::filesystem::path{ Unquoted(command) }.filename().wstring());
            wchar_t comSpec[MAX_PATH]{};
            DWORD comSpecLength = GetEnvironmentVariableW(L"ComSpec", comSpec, MAX_PATH);
            return name == L"cmd" || name == L"cmd.exe"
                || (comSpecLength > 0 && comSpecLength < MAX_PATH && Lowercase(std::filesystem::path{ comSpec }.filename().wstring()) == name);
        }

        bool RunsThroughCmd(std::wstring command, std::wstring const& directory)
        {
            if (IsCmd(command))
            {
                return true;
            }
            command = Unquoted(command);
            auto lower = Lowercase;
            auto isBatch = [&](std::wstring const& extension)
            {
                auto ext = lower(extension);
                return ext == L".bat" || ext == L".cmd";
            };
            auto extension = std::filesystem::path{ command }.extension().wstring();
            if (!extension.empty())
            {
                return isBatch(extension);
            }
            std::wstring pathExt(1024, L'\0');
            pathExt.resize(GetEnvironmentVariableW(L"PATHEXT", pathExt.data(), static_cast<DWORD>(pathExt.size())));
            if (pathExt.empty() || pathExt.size() >= 1024)
            {
                pathExt = L".COM;.EXE;.BAT;.CMD";
            }
            for (size_t start = 0; start < pathExt.size();)
            {
                size_t end = pathExt.find(L';', start);
                end = end == std::wstring::npos ? pathExt.size() : end;
                std::wstring ext = pathExt.substr(start, end - start);
                start = end + 1;
                if (ext.empty())
                {
                    continue;
                }
                bool found = !directory.empty() && GetFileAttributesW((std::filesystem::path{ directory } / (command + ext)).c_str()) != INVALID_FILE_ATTRIBUTES;
                wchar_t foundPath[MAX_PATH];
                found = found || SearchPathW(nullptr, command.c_str(), ext.c_str(), MAX_PATH, foundPath, nullptr) != 0;
                if (found)
                {
                    return isBatch(ext);
                }
            }
            return false;
        }

        // Replaces $(Name) placeholders with details of the file, and $(Prompt) placeholders with the text typed for them.
        // Typed text is used as it is: placeholders in it aren't replaced. With mark, the values are marked (see Marked).
        std::wstring ExpandFilePlaceholders(std::wstring text, FileContext const& file, bool mark = false);
        std::wstring Expand(std::wstring const& text, FileContext const& file, bool mark = false)
        {
            std::wstring result;
            size_t done = 0;
            FindPrompts(text, [&](size_t start, size_t length, Prompt const& prompt)
            {
                result += ExpandFilePlaceholders(text.substr(done, start - done), file, mark);
                if (auto input = file.Inputs.find(prompt.Label); input != file.Inputs.end())
                {
                    result += Marked(input->second, mark);
                }
                done = start + length;
            });
            return result + ExpandFilePlaceholders(text.substr(done), file, mark);
        }

        // Text for a URL's query: UTF-8, with everything but letters, digits and -_.~ written as %XX.
        std::wstring UrlEncode(std::wstring_view text)
        {
            std::string utf8(static_cast<size_t>(WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr)), '\0');
            WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), utf8.data(), static_cast<int>(utf8.size()), nullptr, nullptr);
            std::wstring result;
            for (unsigned char c : utf8)
            {
                if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~')
                {
                    result += static_cast<wchar_t>(c);
                }
                else
                {
                    result += std::format(L"%{:02X}", c);
                }
            }
            return result;
        }

        bool UsesPlaceholder(Tool const& tool, std::wstring_view prefix)
        {
            for (auto const* text : { &tool.Command, &tool.Arguments, &tool.WorkingDirectory })
            {
                if (WithoutPrompts(*text).find(prefix) != std::wstring::npos)
                {
                    return true;
                }
            }
            return false;
        }

        std::wstring ExpandFilePlaceholders(std::wstring text, FileContext const& file, bool mark)
        {
            std::filesystem::path path{ file.Path };
            std::pair<std::wstring_view, std::wstring> values[] = {
                { L"$(FilePath)", path.wstring() },
                { L"$(FileDir)", path.parent_path().wstring() },
                { L"$(FileName)", path.filename().wstring() },
                { L"$(FileNameNoExt)", path.stem().wstring() },
                { L"$(Line)", std::to_wstring(file.Line) },
                { L"$(Column)", std::to_wstring(file.Column) },
                { L"$(SelectedTextUrl)", UrlEncode(file.SelectedText) },
                { L"$(SelectedText)", file.SelectedText },
            };
            // One pass from left to right, so a value put in (a file name or selected text with "$(Line)" in it,
            // say) is never searched for placeholders itself.
            std::wstring result;
            size_t done = 0;
            for (size_t at = text.find(L"$("); at != std::wstring::npos; at = text.find(L"$(", at))
            {
                auto found = std::find_if(std::begin(values), std::end(values), [&](auto const& value)
                {
                    return std::wstring_view{ text }.substr(at).starts_with(value.first);
                });
                if (found == std::end(values))
                {
                    at += 2;
                    continue;
                }
                result.append(text, done, at - done);
                result += Marked(found->second, mark);
                at += found->first.size();
                done = at;
            }
            return result.append(text, done);
        }

        // The entries of a "tools" list: tools, and folders with their own "tools" list. label is the
        // position of the list for error messages ("3 › 2" for the second entry in the third). A bad entry
        // is reported and skipped; the others still load.
        std::vector<Tool> ParseToolList(winrt::Windows::Data::Json::JsonArray const& list, std::wstring const& path, std::wstring const& label, std::vector<std::wstring>& errors)
        {
            std::vector<Tool> result;
            for (uint32_t i = 0; i < list.Size(); ++i)
            {
                auto position = label.empty() ? std::to_wstring(i + 1) : label + L" › " + std::to_wstring(i + 1);
                try
                {
                    if (list.GetAt(i).ValueType() != JsonValueType::Object)
                    {
                        Invalid(L"each tool must be an object");
                    }
                    auto entry = list.GetObjectAt(i);
                    Tool tool;
                    tool.Name = ReadString(entry, L"name", true);
                    tool.Icon = ReadString(entry, L"icon", false);
                    tool.Glyph = ParseGlyph(ReadString(entry, L"glyph", false));
                    if (entry.HasKey(L"tools"))
                    {
                        // A folder: a submenu of the tools it lists.
                        if (entry.GetNamedValue(L"tools").ValueType() != JsonValueType::Array)
                        {
                            Invalid(L"a folder's \"tools\" must be a list of tools");
                        }
                        if (entry.HasKey(L"command"))
                        {
                            Invalid(L"an entry is either a tool, with a \"command\", or a folder, with \"tools\", not both");
                        }
                        tool.IsFolder = true;
                        tool.Children = ParseToolList(entry.GetNamedArray(L"tools"), path, position, errors);
                        result.push_back(std::move(tool));
                        continue;
                    }

                    tool.Command = ReadString(entry, L"command", true);
                    tool.Arguments = entry.HasKey(L"arguments") ? ReadString(entry, L"arguments", false) : L"\"$(FilePath)\"";
                    tool.WorkingDirectory = ReadString(entry, L"workingDirectory", false);
                    if (entry.HasKey(L"saveFirst"))
                    {
                        if (entry.GetNamedValue(L"saveFirst").ValueType() != JsonValueType::Boolean)
                        {
                            Invalid(L"\"saveFirst\" must be true or false");
                        }
                        tool.SaveFirst = entry.GetNamedBoolean(L"saveFirst");
                    }
                    auto output = ReadString(entry, L"output", false);
                    if (!output.empty() && output != L"panel" && output != L"window" && output != L"terminal")
                    {
                        Invalid(L"\"output\" must be \"panel\", \"window\" or \"terminal\"");
                    }
                    tool.CaptureOutput = output == L"panel";
                    tool.Terminal = output == L"terminal";
                    tool.ErrorPattern = ReadString(entry, L"errorPattern", false);
                    if (!tool.ErrorPattern.empty())
                    {
                        try
                        {
                            std::wregex check{ tool.ErrorPattern };
                        }
                        catch (std::regex_error const&)
                        {
                            Invalid(L"\"errorPattern\" isn't a valid regular expression");
                        }
                    }
                    tool.OutputEncoding = ReadString(entry, L"outputEncoding", false);
                    std::wstring_view encodings[] = { L"", L"auto", L"utf-8", L"oem", L"ansi" };
                    if (std::find(std::begin(encodings), std::end(encodings), tool.OutputEncoding) == std::end(encodings))
                    {
                        Invalid(L"\"outputEncoding\" must be \"utf-8\", \"oem\", \"ansi\" or \"auto\"");
                    }
                    result.push_back(std::move(tool));
                }
                catch (winrt::hresult_error const& e)
                {
                    errors.push_back(std::format(L"{}: tool {}: {}", path, position, std::wstring_view{ e.message() }));
                }
            }
            return result;
        }
    }

    std::vector<Tool> LoadTools(std::wstring const& path, std::vector<std::wstring>& errors)
    {
        if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES)
        {
            return {};
        }
        try
        {
            auto json = JsonObject::Parse(textfile::Load(path).Text);
            if (!json.HasKey(L"tools") || json.GetNamedValue(L"tools").ValueType() != JsonValueType::Array)
            {
                Invalid(L"\"tools\" must be a list of tools");
            }
            return ParseToolList(json.GetNamedArray(L"tools"), path, L"", errors);
        }
        catch (winrt::hresult_error const& e)
        {
            errors.push_back(path + L": " + std::wstring{ e.message() });
            return {};
        }
    }

    bool UsesFile(Tool const& tool)
    {
        return UsesPlaceholder(tool, L"$(File");
    }

    bool UsesSelection(Tool const& tool)
    {
        return UsesPlaceholder(tool, L"$(SelectedText");
    }

    std::vector<Prompt> Prompts(Tool const& tool)
    {
        std::vector<Prompt> prompts;
        for (auto const* text : { &tool.Command, &tool.Arguments, &tool.WorkingDirectory })
        {
            FindPrompts(*text, [&](size_t, size_t, Prompt prompt)
            {
                auto same = std::find_if(prompts.begin(), prompts.end(), [&](Prompt const& p) { return p.Label == prompt.Label; });
                if (same == prompts.end())
                {
                    prompts.push_back(std::move(prompt));
                }
                else if (!same->HasDefault && prompt.HasDefault)
                {
                    *same = std::move(prompt);
                }
            });
        }
        return prompts;
    }

    std::wstring ExpandPlaceholders(std::wstring const& text, FileContext const& file)
    {
        return ExpandFilePlaceholders(text, file);
    }

    namespace
    {
        // text as one argument, quoted so that CommandLineToArgvW (and so wt.exe) reads it back as it is.
        std::wstring QuoteArgument(std::wstring_view text)
        {
            std::wstring result = L"\"";
            size_t backslashes = 0;
            for (wchar_t c : text)
            {
                if (c == L'\\')
                {
                    ++backslashes;
                    continue;
                }
                result.append(c == L'"' ? backslashes * 2 + 1 : backslashes, L'\\');
                backslashes = 0;
                result += c;
            }
            result.append(backslashes * 2, L'\\');
            return result + L'"';
        }

        // Arguments for wt.exe that make it run commandLine as it is. wt splits its command line into arguments,
        // then joins those after "--" with spaces to make the command, quoting only the ones with a space in them,
        // so quotes in the command would be lost. And a ";" in them starts another tab, unless written "\;". So
        // each piece of commandLine between spaces is passed as an argument of its own, with its ";" escaped:
        // without spaces they aren't quoted, and joined again they make commandLine (an empty piece, between
        // two spaces, gives the second space back).
        std::wstring ForWindowsTerminal(std::wstring const& commandLine)
        {
            std::wstring result;
            for (size_t start = 0;;)
            {
                size_t space = commandLine.find(L' ', start);
                std::wstring piece = commandLine.substr(start, space == std::wstring::npos ? std::wstring::npos : space - start);
                std::wstring escaped;
                for (wchar_t c : piece)
                {
                    if (c == L';')
                    {
                        escaped += L'\\';
                    }
                    escaped += c;
                }
                result += (result.empty() ? L"" : L" ") + QuoteArgument(escaped);
                if (space == std::wstring::npos)
                {
                    return result;
                }
                start = space + 1;
            }
        }

        // Runs the command in a new tab of Windows Terminal. Terminal starts it as CreateProcess does, which
        // only runs programs and only finds one on the PATH by its full name, so the program is found here as
        // ShellExecute would, and batch files are run through cmd.exe. arguments has its values marked.
        std::optional<std::wstring> RunInTerminal(Tool const& tool, std::wstring const& command, std::wstring const& arguments,
                                                  std::wstring const& directory, HWND owner)
        {
            auto program = FindProgramFile(command, directory);
            if (program.empty())
            {
                return std::format(L"Couldn't run \"{}\" in Windows Terminal: \"{}\" wasn't found.", tool.Name, command);
            }
            auto extension = Lowercase(std::filesystem::path{ program }.extension().wstring());
            bool isBatch = extension == L".bat" || extension == L".cmd";
            if (!isBatch && extension != L".exe" && extension != L".com")
            {
                return std::format(L"Couldn't run \"{}\" in Windows Terminal: \"{}\" isn't a program or batch file.", tool.Name, program);
            }

            // As in RunTool, cmd.exe and batch files get the values in their arguments escaped for cmd.
            std::wstring commandLine = L"\"" + program + L"\"";
            if (IsCmd(command) || isBatch)
            {
                SetEnvironmentVariableW(std::wstring{ PercentSignVariable }.c_str(), L"%");
            }
            if (IsCmd(command))
            {
                auto cmdArguments = ForCmdExe(arguments, Lowercase(tool.Arguments).find(L"/v:") == std::wstring::npos);
                commandLine += cmdArguments.empty() ? L"" : L" " + cmdArguments;
            }
            else if (isBatch)
            {
                std::wstring shell(MAX_PATH, L'\0');
                shell.resize(GetEnvironmentVariableW(L"ComSpec", shell.data(), MAX_PATH));
                if (shell.empty())
                {
                    shell = L"cmd.exe";
                }
                // /s: cmd removes just the outer quotes, leaving "program" arguments. /v:off: a ! in a value stays.
                commandLine = L"\"" + shell + L"\" /v:off /s /c \"" + commandLine + (arguments.empty() ? L"" : L" " + EscapeForCmd(arguments)) + L"\"";
            }
            else if (auto plain = Unmarked(arguments); !plain.empty())
            {
                commandLine += L" " + plain;
            }

            // A new tab with the default profile, in the tool's folder. Terminal's own window settings decide
            // which window it opens in; it gets RadPad's environment, with RADPAD_PERCENT_SIGN.
            std::wstring wtArguments = (directory.empty() ? L"" : L"-d " + QuoteArgument(directory) + L" ") + L"-- " + ForWindowsTerminal(commandLine);
            SHELLEXECUTEINFOW info{ sizeof(info) };
            info.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
            info.hwnd = owner;
            info.lpFile = L"wt.exe";
            info.lpParameters = wtArguments.c_str();
            info.nShow = SW_SHOWNORMAL;
            if (!ShellExecuteExW(&info))
            {
                DWORD error = GetLastError();
                if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)
                {
                    return std::format(L"Couldn't run \"{}\": it runs in Windows Terminal, which isn't installed.", tool.Name);
                }
                auto message = winrt::hresult_error(HRESULT_FROM_WIN32(error)).message();
                return std::format(L"Couldn't run \"{}\" in Windows Terminal.\n\n{}", tool.Name, std::wstring_view{ message });
            }
            return std::nullopt;
        }
    }

    std::optional<std::wstring> RunTool(Tool const& tool, FileContext const& file, HWND owner)
    {
        auto command = Expand(tool.Command, file);
        auto directory = tool.WorkingDirectory.empty() ? std::filesystem::path{ file.Path }.parent_path().wstring() : Expand(tool.WorkingDirectory, file);
        // cmd.exe, and a batch file, which runs through it, read their arguments as a command line, so the
        // values of placeholders are escaped for cmd as for captured tools. Other programs get them as they are.
        auto arguments = Expand(tool.Arguments, file, true);
        if (tool.Terminal)
        {
            return RunInTerminal(tool, command, arguments, directory, owner);
        }
        if (RunsThroughCmd(command, directory))
        {
            SetEnvironmentVariableW(std::wstring{ PercentSignVariable }.c_str(), L"%");
            // ^ can't stop a ! from a value being expanded when delayed expansion is turned on (in the registry),
            // so cmd gets /v:off, unless the tool chooses with /v: itself. A batch file run by name doesn't expand
            // ! in its arguments, so it needs nothing.
            arguments = IsCmd(command) ? ForCmdExe(arguments, Lowercase(tool.Arguments).find(L"/v:") == std::wstring::npos) : EscapeForCmd(arguments);
        }
        else
        {
            arguments = Unmarked(arguments);
        }

        // ShellExecute rather than CreateProcess, so commands on the PATH or registered with Windows,
        // batch files and documents all work.
        SHELLEXECUTEINFOW info{ sizeof(info) };
        info.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
        info.hwnd = owner;
        info.lpFile = command.c_str();
        info.lpParameters = arguments.empty() ? nullptr : arguments.c_str();
        info.lpDirectory = directory.empty() ? nullptr : directory.c_str();
        info.nShow = SW_SHOWNORMAL;
        if (!ShellExecuteExW(&info))
        {
            auto message = winrt::hresult_error(HRESULT_FROM_WIN32(GetLastError())).message();
            return std::format(L"Couldn't run \"{}\" ({}).\n\n{}", tool.Name, command, std::wstring_view{ message });
        }
        return std::nullopt;
    }

    bool LoadToolIcon(Tool const& tool, int size, std::vector<uint8_t>& pixels)
    {
        // The icon setting: an image file, or "file,index" for one of the icons in an .exe or .dll.
        std::wstring file;
        std::optional<int> index;
        if (!tool.Icon.empty())
        {
            file = ExpandEnvironment(tool.Icon);
            size_t comma = file.find_last_of(L',');
            wchar_t* end = nullptr;
            if (comma != std::wstring::npos && comma + 1 < file.size())
            {
                long value = wcstol(file.c_str() + comma + 1, &end, 10);
                if (*end == 0)
                {
                    index = static_cast<int>(value);
                    file.resize(comma);
                }
            }
        }
        else
        {
            file = FindProgram(tool.Command);
        }
        if (file.empty())
        {
            return false;
        }

        try
        {
            auto wic = winrt::create_instance<IWICImagingFactory>(CLSID_WICImagingFactory);
            winrt::com_ptr<IWICBitmapSource> source;
            if (index)
            {
                HICON icon = nullptr;
                if (FAILED(SHDefExtractIconW(file.c_str(), *index, 0, &icon, nullptr, MAKELONG(size, 16))) || !icon)
                {
                    return false;
                }
                winrt::com_ptr<IWICBitmap> bitmap;
                HRESULT hr = wic->CreateBitmapFromHICON(icon, bitmap.put());
                DestroyIcon(icon);
                winrt::check_hresult(hr);
                source = bitmap;
            }
            else
            {
                // The shell gives a program's or document's icon, or an image file's picture.
                winrt::com_ptr<IShellItemImageFactory> factory;
                winrt::check_hresult(SHCreateItemFromParsingName(file.c_str(), nullptr, IID_PPV_ARGS(factory.put())));
                auto extension = std::filesystem::path{ file }.extension().native();
                bool image = false;
                for (wchar_t const* e : { L".png", L".ico", L".jpg", L".jpeg", L".bmp", L".gif" })
                {
                    image = image || NamesEqual(extension, e);
                }
                HBITMAP hbitmap = nullptr;
                winrt::check_hresult(factory->GetImage({ size, size }, image ? SIIGBF_RESIZETOFIT : SIIGBF_ICONONLY, &hbitmap));
                winrt::com_ptr<IWICBitmap> bitmap;
                HRESULT hr = wic->CreateBitmapFromHBITMAP(hbitmap, nullptr, WICBitmapUsePremultipliedAlpha, bitmap.put());
                DeleteObject(hbitmap);
                winrt::check_hresult(hr);
                source = bitmap;
            }

            UINT width = 0, height = 0;
            winrt::check_hresult(source->GetSize(&width, &height));
            if (width != static_cast<UINT>(size) || height != static_cast<UINT>(size))
            {
                winrt::com_ptr<IWICBitmapScaler> scaler;
                winrt::check_hresult(wic->CreateBitmapScaler(scaler.put()));
                winrt::check_hresult(scaler->Initialize(source.get(), size, size, WICBitmapInterpolationModeHighQualityCubic));
                source = scaler;
            }
            winrt::com_ptr<IWICFormatConverter> converter;
            winrt::check_hresult(wic->CreateFormatConverter(converter.put()));
            winrt::check_hresult(converter->Initialize(source.get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom));
            pixels.resize(static_cast<size_t>(size) * size * 4);
            winrt::check_hresult(converter->CopyPixels(nullptr, size * 4, static_cast<UINT>(pixels.size()), pixels.data()));
            return true;
        }
        catch (winrt::hresult_error const&)
        {
            return false; // no icon rather than an error: the tool still works
        }
    }

    // ---------------------------------------------------------------------------------------------
    // Running a tool with its output captured
    // ---------------------------------------------------------------------------------------------

    namespace
    {
        // Turns the bytes a tool writes into text. With no encoding given, output is read as UTF-8 until
        // something that isn't valid UTF-8 turns up, then in the console's code page (which cmd's own
        // commands use). Line breaks become '\r'; a lone '\r' (progress lines that rewrite themselves) is dropped.
        class OutputDecoder
        {
        public:
            explicit OutputDecoder(std::wstring const& encoding)
            {
                if (encoding == L"utf-8") m_codePage = CP_UTF8, m_detect = false;
                else if (encoding == L"oem") m_codePage = GetOEMCP(), m_detect = false;
                else if (encoding == L"ansi") m_codePage = GetACP(), m_detect = false;
            }

            std::wstring Decode(char const* data, size_t size, bool last)
            {
                m_bytes.append(data, size);
                // Not UTF-8 after all: from here on, the console's code page.
                if (m_detect && m_codePage == CP_UTF8)
                {
                    size_t valid = last ? m_bytes.size() : CompleteUtf8();
                    if (valid > 0 && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, m_bytes.data(), static_cast<int>(valid), nullptr, 0) == 0)
                    {
                        m_codePage = GetOEMCP();
                        m_detect = false;
                    }
                }
                // A character split between reads waits for the rest.
                size_t complete = last ? m_bytes.size() : m_codePage == CP_UTF8 ? CompleteUtf8() : CompleteDoubleByte();
                std::wstring text = Convert(std::string_view{ m_bytes }.substr(0, complete));
                m_bytes.erase(0, complete);
                return Normalize(text, last);
            }

        private:
            // How many of the bytes make whole UTF-8 characters: all but an incomplete one at the end.
            size_t CompleteUtf8() const
            {
                for (size_t back = 1; back <= 3 && back <= m_bytes.size(); ++back)
                {
                    auto c = static_cast<unsigned char>(m_bytes[m_bytes.size() - back]);
                    if ((c & 0xC0) == 0x80)
                    {
                        continue; // a continuation byte
                    }
                    size_t length = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
                    return length > back ? m_bytes.size() - back : m_bytes.size();
                }
                return m_bytes.size();
            }

            // The same for a double-byte code page (932, 936, 949, 950): all but a lead byte at the end whose
            // second byte hasn't come yet. A second byte can look like a lead byte, so the characters are
            // counted from the start, which is always the start of one.
            size_t CompleteDoubleByte() const
            {
                CPINFO info{};
                if (!GetCPInfo(m_codePage, &info) || info.MaxCharSize < 2)
                {
                    return m_bytes.size();
                }
                size_t i = 0;
                while (i < m_bytes.size())
                {
                    i += IsDBCSLeadByteEx(m_codePage, static_cast<BYTE>(m_bytes[i])) ? 2 : 1;
                }
                return i > m_bytes.size() ? m_bytes.size() - 1 : m_bytes.size();
            }

            std::wstring Convert(std::string_view bytes) const
            {
                int length = bytes.empty() ? 0 : MultiByteToWideChar(m_codePage, 0, bytes.data(), static_cast<int>(bytes.size()), nullptr, 0);
                std::wstring text(static_cast<size_t>(std::max(length, 0)), L'\0');
                if (length > 0)
                {
                    MultiByteToWideChar(m_codePage, 0, bytes.data(), static_cast<int>(bytes.size()), text.data(), length);
                }
                return text;
            }

            std::wstring Normalize(std::wstring const& text, bool last)
            {
                std::wstring result;
                std::wstring input = m_pendingCR ? L"\r" + text : text;
                m_pendingCR = false;
                for (size_t i = 0; i < input.size(); ++i)
                {
                    wchar_t c = input[i];
                    if (c == L'\r')
                    {
                        if (i + 1 == input.size() && !last)
                        {
                            m_pendingCR = true; // a \r\n split between reads
                        }
                        else if (input[i + 1 < input.size() ? i + 1 : i] == L'\n' && i + 1 < input.size())
                        {
                            result += L'\r';
                            ++i;
                        }
                        continue;
                    }
                    result += c == L'\n' ? L'\r' : c;
                }
                return result;
            }

            UINT m_codePage{ CP_UTF8 };
            bool m_detect{ true };
            std::string m_bytes;
            bool m_pendingCR{ false };
        };

        void CloseIfOpen(HANDLE& handle)
        {
            if (handle && handle != INVALID_HANDLE_VALUE)
            {
                CloseHandle(handle);
            }
            handle = nullptr;
        }
    }

    RunningTool::~RunningTool()
    {
        // Closing the job ends the tool and everything it started, if they're still running.
        CloseIfOpen(m_process);
        CloseIfOpen(m_job);
    }

    void RunningTool::Stop()
    {
        if (m_running)
        {
            m_stopped = true;
            TerminateJobObject(m_job, 1);
        }
    }

    std::shared_ptr<RunningTool> StartCaptured(Tool const& tool, FileContext const& file, RunningTool::Events events,
                                               std::wstring& commandLine, std::wstring& directory, std::wstring& error)
    {
        // Through cmd.exe, so batch files, cmd's own commands and anything on the PATH all work.
        // The values of placeholders are escaped for cmd (see EscapeForCmd), so they're passed on as text.
        auto command = Expand(tool.Command, file, true);
        auto arguments = Expand(tool.Arguments, file, true);
        directory = tool.WorkingDirectory.empty() ? std::filesystem::path{ file.Path }.parent_path().wstring() : Expand(tool.WorkingDirectory, file);
        auto plainCommand = Unmarked(command);
        bool needsQuotes = !plainCommand.empty() && plainCommand.find_first_of(L" \t&()^") != std::wstring::npos && plainCommand.front() != L'"';
        auto markedLine = (needsQuotes ? L"\"" + command + L"\"" : command) + (arguments.empty() ? L"" : L" " + arguments);
        commandLine = Unmarked(markedLine);
        std::wstring shell(MAX_PATH, L'\0');
        shell.resize(GetEnvironmentVariableW(L"ComSpec", shell.data(), MAX_PATH));
        if (shell.empty())
        {
            shell = L"cmd.exe";
        }
        SetEnvironmentVariableW(std::wstring{ PercentSignVariable }.c_str(), L"%");
        // /v:off so ! is plain text even where delayed expansion is turned on for every cmd.
        std::wstring fullCommand = L"\"" + shell + L"\" /d /v:off /s /c \"" + EscapeForCmd(markedLine) + L"\"";

        // Pipes for its output and errors, and the null device as its input so it can't wait for typing.
        SECURITY_ATTRIBUTES inherit{ sizeof(inherit), nullptr, TRUE };
        HANDLE outRead{}, outWrite{}, errRead{}, errWrite{};
        HANDLE input = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr);
        auto cleanUp = [&]
        {
            CloseIfOpen(outRead); CloseIfOpen(outWrite); CloseIfOpen(errRead); CloseIfOpen(errWrite); CloseIfOpen(input);
        };
        if (input == INVALID_HANDLE_VALUE || !CreatePipe(&outRead, &outWrite, &inherit, 0) || !CreatePipe(&errRead, &errWrite, &inherit, 0))
        {
            error = winrt::hresult_error(HRESULT_FROM_WIN32(GetLastError())).message();
            cleanUp();
            return nullptr;
        }
        SetHandleInformation(outRead, HANDLE_FLAG_INHERIT, 0);
        SetHandleInformation(errRead, HANDLE_FLAG_INHERIT, 0);

        // Only these three handles are passed on to the tool.
        HANDLE inherited[] = { input, outWrite, errWrite };
        SIZE_T attributeSize = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &attributeSize);
        std::vector<char> attributeBuffer(attributeSize);
        auto attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributeBuffer.data());
        InitializeProcThreadAttributeList(attributes, 1, 0, &attributeSize);
        UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited, sizeof(inherited), nullptr, nullptr);

        STARTUPINFOEXW startup{};
        startup.StartupInfo.cb = sizeof(startup);
        startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        startup.StartupInfo.hStdInput = input;
        startup.StartupInfo.hStdOutput = outWrite;
        startup.StartupInfo.hStdError = errWrite;
        startup.lpAttributeList = attributes;

        // In a job, so stopping it (or closing RadPad) also ends anything it started.
        auto running = std::make_shared<RunningTool>();
        running->m_job = CreateJobObjectW(nullptr, nullptr);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(running->m_job, JobObjectExtendedLimitInformation, &limits, sizeof(limits));

        PROCESS_INFORMATION process{};
        BOOL started = CreateProcessW(nullptr, fullCommand.data(), nullptr, nullptr, TRUE,
                                      CREATE_SUSPENDED | CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT,
                                      nullptr, directory.empty() ? nullptr : directory.c_str(), &startup.StartupInfo, &process);
        DWORD startError = GetLastError();
        DeleteProcThreadAttributeList(attributes);
        CloseIfOpen(outWrite);
        CloseIfOpen(errWrite);
        CloseIfOpen(input);
        if (!started)
        {
            error = winrt::hresult_error(HRESULT_FROM_WIN32(startError)).message();
            cleanUp();
            return nullptr;
        }
        AssignProcessToJobObject(running->m_job, process.hProcess);
        ResumeThread(process.hThread);
        CloseHandle(process.hThread);
        running->m_process = process.hProcess;

        // One thread reads each stream; another waits for the tool to finish. They keep the RunningTool alive.
        auto events_ = std::make_shared<RunningTool::Events>(std::move(events));
        auto encoding = tool.OutputEncoding;
        auto reader = [running, events_, encoding](HANDLE pipe, bool isError)
        {
            OutputDecoder decoder{ encoding };
            char buffer[8192];
            DWORD read = 0;
            while (ReadFile(pipe, buffer, sizeof(buffer), &read, nullptr) && read > 0)
            {
                if (auto text = decoder.Decode(buffer, read, false); !text.empty())
                {
                    events_->Output(std::move(text), isError);
                }
            }
            if (auto text = decoder.Decode(nullptr, 0, true); !text.empty())
            {
                events_->Output(std::move(text), isError);
            }
            CloseHandle(pipe);
        };
        auto outThread = std::make_shared<std::thread>(reader, outRead, false);
        auto errThread = std::make_shared<std::thread>(reader, errRead, true);
        std::thread([running, events_, outThread, errThread]
        {
            WaitForSingleObject(running->m_process, INFINITE);
            DWORD exitCode = 0;
            GetExitCodeProcess(running->m_process, &exitCode);
            // Output still in the pipes is read first. Something the tool started may keep a pipe open
            // after it exits, so stop reading after a moment.
            for (auto const& thread : { outThread, errThread })
            {
                auto handle = static_cast<HANDLE>(thread->native_handle());
                if (WaitForSingleObject(handle, 2000) == WAIT_TIMEOUT)
                {
                    do
                    {
                        CancelSynchronousIo(handle); // retried in case it was between reads
                    } while (WaitForSingleObject(handle, 100) == WAIT_TIMEOUT);
                }
                thread->join();
            }
            // Not running only once Finished has been called, so a caller that waits for that knows the
            // Finished event has been raised.
            events_->Finished(running->m_stopped ? std::nullopt : std::optional<DWORD>{ exitCode });
            running->m_running = false;
        }).detach();
        return running;
    }

    std::wstring ExampleToolsFile()
    {
        return LR"json({
  "tools": [
    {
      "name": "Show in Explorer",
      "command": "explorer.exe",
      "arguments": "/select,\"$(FilePath)\"",
      "saveFirst": false
    },
    {
      "name": "Command prompt here",
      "command": "cmd.exe",
      "arguments": "",
      "saveFirst": false
    },
    {
      "name": "Search Google",
      "glyph": "E721",
      "command": "https://www.google.com/search?q=$(SelectedTextUrl)",
      "arguments": "",
      "saveFirst": false
    }
  ]
}
)json";
    }
}
