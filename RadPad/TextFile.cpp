#include "pch.h"
#include "TextFile.h"

namespace textfile
{
    namespace
    {
        std::optional<std::wstring> Decode(UINT codePage, std::string_view bytes, DWORD flags)
        {
            if (bytes.empty())
            {
                return std::wstring{};
            }

            int length = MultiByteToWideChar(codePage, flags, bytes.data(), static_cast<int>(bytes.size()), nullptr, 0);
            if (length == 0)
            {
                return std::nullopt;
            }

            std::wstring text(static_cast<size_t>(length), L'\0');
            MultiByteToWideChar(codePage, flags, bytes.data(), static_cast<int>(bytes.size()), text.data(), length);
            return text;
        }

        std::wstring DecodeUtf16(std::string_view bytes, bool bigEndian)
        {
            std::wstring text(bytes.size() / 2, L'\0');
            for (size_t i = 0; i < text.size(); ++i)
            {
                auto first = static_cast<unsigned char>(bytes[2 * i]);
                auto second = static_cast<unsigned char>(bytes[2 * i + 1]);
                text[i] = bigEndian ? static_cast<wchar_t>((first << 8) | second)
                                    : static_cast<wchar_t>((second << 8) | first);
            }
            return text;
        }

        std::string Encode(UINT codePage, std::wstring_view text)
        {
            if (text.empty())
            {
                return {};
            }

            // Characters that can't be written would be changed without a word, so refuse rather than lose them.
            // In ANSI they're those the code page doesn't have, which would become '?' (or a look-alike, which is
            // no better). UTF-8 has every character, but not half of one: a lone surrogate, which a damaged UTF-16
            // file can have, would become U+FFFD. ANSI is UTF-8 on PCs with Windows' "Use Unicode UTF-8" setting,
            // so it's checked as UTF-8 there (WideCharToMultiByte refuses the ANSI check for UTF-8).
            if (codePage == CP_ACP)
            {
                codePage = GetACP();
            }
            bool utf8 = codePage == CP_UTF8;
            DWORD flags = utf8 ? WC_ERR_INVALID_CHARS : WC_NO_BEST_FIT_CHARS;
            BOOL usedDefault = FALSE;
            int length = WideCharToMultiByte(codePage, flags, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, utf8 ? nullptr : &usedDefault);
            if (length == 0)
            {
                if (GetLastError() == ERROR_NO_UNICODE_TRANSLATION)
                {
                    throw winrt::hresult_error(HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION),
                        L"It has a broken character (half of a UTF-16 surrogate pair), which UTF-8 can't hold, so it would be lost. "
                        L"Save it as UTF-16 instead, with the encoding button on the status bar or in Save As, or remove the character.");
                }
                winrt::throw_last_error();
            }
            if (usedDefault)
            {
                throw winrt::hresult_error(HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION),
                    L"Some of its characters can't be saved as ANSI, which only has this PC's code page, and would be lost. "
                    L"Choose another encoding, such as UTF-8, with the encoding button on the status bar or in Save As.");
            }

            std::string bytes(static_cast<size_t>(length), '\0');
            WideCharToMultiByte(codePage, flags, text.data(), static_cast<int>(text.size()), bytes.data(), length, nullptr, nullptr);
            return bytes;
        }

        // Whether bytes without a BOM look like UTF-16, from where the zero bytes are: text that's mostly ASCII,
        // as most is, has a zero in the high byte of nearly every character, and almost never in the low byte.
        std::optional<bool> DetectUtf16(std::string_view bytes) // true for big-endian
        {
            if (bytes.size() < 2 || bytes.size() % 2 != 0 || bytes.find('\0') == std::string_view::npos)
            {
                return std::nullopt;
            }
            size_t pairs = std::min<size_t>(bytes.size() / 2, 4096);
            size_t evenZeros = 0, oddZeros = 0;
            for (size_t i = 0; i < pairs; ++i)
            {
                evenZeros += bytes[2 * i] == '\0';
                oddZeros += bytes[2 * i + 1] == '\0';
            }
            if (oddZeros >= pairs / 4 && evenZeros * 8 <= oddZeros)
            {
                return false;
            }
            if (evenZeros >= pairs / 4 && oddZeros * 8 <= evenZeros)
            {
                return true;
            }
            return std::nullopt;
        }

        void WriteAll(HANDLE file, std::string_view bytes)
        {
            size_t total = 0;
            while (total < bytes.size())
            {
                DWORD chunk = static_cast<DWORD>(std::min<size_t>(bytes.size() - total, 1u << 30));
                DWORD written = 0;
                winrt::check_bool(WriteFile(file, bytes.data() + total, chunk, &written, nullptr));
                if (written == 0)
                {
                    throw winrt::hresult_error(HRESULT_FROM_WIN32(ERROR_WRITE_FAULT), L"The file couldn't be written completely.");
                }
                total += written;
            }
        }

        // Saves by writing a new file next to the original and swapping it in, so that if anything fails (a full
        // disk, a lost network connection) the original is still there as it was. ReplaceFileW keeps the
        // original's attributes (hidden and system ones included), permissions and creation time. Returns false,
        // having changed nothing, when this way can't be used, so the caller writes the file in place instead:
        // for a link (replacing would turn a symbolic link into a file, or split a hard link off), when the folder
        // can't have a new file created in it, or when another program has the file open in a way that stops it
        // being replaced. A new file is just written.
        bool SaveByReplacing(std::wstring const& path, std::string_view bytes)
        {
            winrt::file_handle existing{ CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                                     nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr) };
            if (!existing)
            {
                DWORD error = GetLastError();
                if (error != ERROR_FILE_NOT_FOUND)
                {
                    return false;
                }
                winrt::file_handle file{ CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr) };
                if (!file)
                {
                    winrt::throw_last_error();
                }
                try
                {
                    WriteAll(file.get(), bytes);
                }
                catch (...)
                {
                    file.close();
                    DeleteFileW(path.c_str()); // nothing was there before, so don't leave part of a file
                    throw;
                }
                return true;
            }
            BY_HANDLE_FILE_INFORMATION info{};
            if (!GetFileInformationByHandle(existing.get(), &info) || (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) || info.nNumberOfLinks > 1)
            {
                return false;
            }
            existing.close();

            std::wstring temp = std::format(L"{}.radpad-{:x}-{:x}.tmp", path, GetCurrentProcessId(), GetTickCount64());
            winrt::file_handle file{ CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr) };
            if (!file)
            {
                return false;
            }
            try
            {
                WriteAll(file.get(), bytes);
                winrt::check_bool(FlushFileBuffers(file.get()));
            }
            catch (...)
            {
                file.close();
                DeleteFileW(temp.c_str());
                throw; // the original wasn't touched
            }
            file.close();
            // With a backup name, ReplaceFileW moves the original there, so if it fails part-way the original
            // can be found and put back. Without one, some failures leave the original deleted, or renamed to a
            // name nobody knows.
            std::wstring backup = temp + L".old";
            if (!ReplaceFileW(path.c_str(), temp.c_str(), backup.c_str(), REPLACEFILE_IGNORE_MERGE_ERRORS | REPLACEFILE_IGNORE_ACL_ERRORS, nullptr, nullptr))
            {
                DWORD error = GetLastError();
                // The original was moved to the backup name, but the new file couldn't be moved into its place,
                // though it has taken the original's attributes. Try that move again.
                if (error == ERROR_UNABLE_TO_MOVE_REPLACEMENT_2 && MoveFileExW(temp.c_str(), path.c_str(), 0))
                {
                    DeleteFileW(backup.c_str());
                    return true;
                }
                // Otherwise put the original back if it was moved, and write the file in place instead. If it can't
                // be put back, the backup is kept, so the original isn't lost.
                if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES && GetFileAttributesW(backup.c_str()) != INVALID_FILE_ATTRIBUTES)
                {
                    MoveFileExW(backup.c_str(), path.c_str(), 0);
                }
                DeleteFileW(temp.c_str());
                return false;
            }
            DeleteFileW(backup.c_str());
            return true;
        }

        // Saves by overwriting the file. It isn't truncated when opened, so an existing hidden or system file can
        // be written, and the space the new contents need is reserved first, so a full disk is found before any
        // of the old contents are overwritten.
        void SaveInPlace(std::wstring const& path, std::string_view bytes)
        {
            winrt::file_handle file{ CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr) };
            if (!file)
            {
                winrt::throw_last_error();
            }
            LARGE_INTEGER size{};
            winrt::check_bool(GetFileSizeEx(file.get(), &size));
            LARGE_INTEGER length{};
            length.QuadPart = static_cast<LONGLONG>(bytes.size());
            if (length.QuadPart > size.QuadPart)
            {
                winrt::check_bool(SetFilePointerEx(file.get(), length, nullptr, FILE_BEGIN));
                winrt::check_bool(SetEndOfFile(file.get()));
                winrt::check_bool(SetFilePointerEx(file.get(), LARGE_INTEGER{}, nullptr, FILE_BEGIN));
            }
            WriteAll(file.get(), bytes);
            winrt::check_bool(SetEndOfFile(file.get()));
        }

        void AppendUtf16(std::string& bytes, std::wstring_view text, bool bigEndian)
        {
            bytes.reserve(bytes.size() + text.size() * 2);
            for (wchar_t c : text)
            {
                char high = static_cast<char>((c >> 8) & 0xFF);
                char low = static_cast<char>(c & 0xFF);
                bytes.push_back(bigEndian ? high : low);
                bytes.push_back(bigEndian ? low : high);
            }
        }

        // The file's line ending: the most common kind of line break in it, so saving changes as few lines as
        // possible. A tie goes to the kind that comes first. Text with no line breaks counts as CRLF. Sets mixed
        // when there's more than one kind.
        LineEnding DetectLineEnding(std::wstring_view text, bool& mixed)
        {
            size_t counts[3]{}; // by LineEnding
            int order[3]{ 3, 3, 3 };
            int kinds = 0;
            for (size_t i = 0; i < text.size(); ++i)
            {
                int kind;
                if (text[i] == L'\r')
                {
                    kind = i + 1 < text.size() && text[i + 1] == L'\n' ? static_cast<int>(LineEnding::CRLF) : static_cast<int>(LineEnding::CR);
                    i += kind == static_cast<int>(LineEnding::CRLF);
                }
                else if (text[i] == L'\n')
                {
                    kind = static_cast<int>(LineEnding::LF);
                }
                else
                {
                    continue;
                }
                if (counts[kind]++ == 0)
                {
                    order[kind] = kinds++;
                }
            }
            mixed = kinds > 1;
            if (kinds == 0)
            {
                return LineEnding::CRLF;
            }
            int best = 0;
            for (int kind = 1; kind < 3; ++kind)
            {
                if (counts[kind] > counts[best] || (counts[kind] == counts[best] && order[kind] < order[best]))
                {
                    best = kind;
                }
            }
            return static_cast<LineEnding>(best);
        }

        std::wstring ConvertLineBreaks(std::wstring_view text, LineEnding eol)
        {
            std::wstring_view lineBreak = eol == LineEnding::CRLF ? L"\r\n" : eol == LineEnding::LF ? L"\n" : L"\r";
            std::wstring result;
            result.reserve(text.size() + text.size() / 16);
            for (size_t i = 0; i < text.size(); ++i)
            {
                wchar_t c = text[i];
                if (c == L'\r' || c == L'\n')
                {
                    if (c == L'\r' && i + 1 < text.size() && text[i + 1] == L'\n')
                    {
                        ++i;
                    }
                    result.append(lineBreak);
                }
                else
                {
                    result.push_back(c);
                }
            }
            return result;
        }
    }

    std::wstring_view EncodingName(TextEncoding encoding)
    {
        switch (encoding)
        {
        case TextEncoding::Utf8: return L"UTF-8";
        case TextEncoding::Utf8Bom: return L"UTF-8 with BOM";
        case TextEncoding::Utf16LE: return L"UTF-16 LE";
        case TextEncoding::Utf16BE: return L"UTF-16 BE";
        case TextEncoding::Ansi: return L"ANSI";
        }
        return L"";
    }

    std::wstring_view LineEndingName(LineEnding eol)
    {
        switch (eol)
        {
        case LineEnding::CRLF: return L"Windows (CRLF)";
        case LineEnding::LF: return L"Unix (LF)";
        case LineEnding::CR: return L"Macintosh (CR)";
        }
        return L"";
    }

    std::wstring NormalizeLineBreaks(std::wstring_view text)
    {
        std::wstring result;
        result.reserve(text.size());
        for (size_t i = 0; i < text.size(); ++i)
        {
            wchar_t c = text[i];
            if (c == L'\r' && i + 1 < text.size() && text[i + 1] == L'\n')
            {
                ++i;
            }
            result.push_back(c == L'\n' ? L'\r' : c);
        }
        return result;
    }

    LoadedText Load(std::wstring const& path)
    {
        winrt::file_handle file{ CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                             nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr) };
        if (!file)
        {
            winrt::throw_last_error();
        }

        LARGE_INTEGER size{};
        winrt::check_bool(GetFileSizeEx(file.get(), &size));
        if (static_cast<uint64_t>(size.QuadPart) > MaxFileSize)
        {
            throw winrt::hresult_error(HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE), L"The file is too large to open.");
        }

        std::string bytes(static_cast<size_t>(size.QuadPart), '\0');
        size_t total = 0;
        while (total < bytes.size())
        {
            DWORD read = 0;
            winrt::check_bool(ReadFile(file.get(), bytes.data() + total, static_cast<DWORD>(bytes.size() - total), &read, nullptr));
            if (read == 0)
            {
                break;
            }
            total += read;
        }
        bytes.resize(total);
        return FromBytes(bytes);
    }

    LoadedText FromBytes(std::string_view view)
    {
        LoadedText result;
        // Bytes that aren't valid in the encoding would be shown as U+FFFD and saved that way, changing them, so
        // every encoding is read strictly. A UTF-8 BOM followed by bytes that aren't UTF-8 is read as ANSI,
        // which keeps every byte (the BOM shows as three characters at the start).
        std::optional<std::wstring> utf8Bom;
        if (view.starts_with("\xEF\xBB\xBF") && (utf8Bom = Decode(CP_UTF8, view.substr(3), MB_ERR_INVALID_CHARS)))
        {
            result.Encoding = TextEncoding::Utf8Bom;
            result.Text = std::move(*utf8Bom);
        }
        else if (view.starts_with("\xFF\xFE") || view.starts_with("\xFE\xFF") || DetectUtf16(view))
        {
            // With a BOM, or without one (saving adds it).
            bool bom = view.starts_with("\xFF\xFE") || view.starts_with("\xFE\xFF");
            bool bigEndian = bom ? view.starts_with("\xFE\xFF") : *DetectUtf16(view);
            auto body = bom ? view.substr(2) : view;
            if (body.size() % 2 != 0)
            {
                // Half a character at the end: it can't be shown, so saving would lose it.
                throw winrt::hresult_error(HRESULT_FROM_WIN32(ERROR_BAD_FORMAT),
                    L"It's UTF-16 but has an odd number of bytes, so it's damaged or isn't text. It isn't opened, as saving it could lose its last byte.");
            }
            result.Encoding = bigEndian ? TextEncoding::Utf16BE : TextEncoding::Utf16LE;
            result.Text = DecodeUtf16(body, bigEndian);
        }
        else if (auto utf8 = Decode(CP_UTF8, view, MB_ERR_INVALID_CHARS))
        {
            result.Encoding = TextEncoding::Utf8;
            result.Text = std::move(*utf8);
        }
        else if (auto ansi = Decode(CP_ACP, view, MB_ERR_INVALID_CHARS))
        {
            result.Encoding = TextEncoding::Ansi;
            result.Text = std::move(*ansi);
        }
        else
        {
            // Not valid in this PC's code page either: on a PC whose ANSI code page is UTF-8 (Windows' "Use
            // Unicode UTF-8" setting) any file that isn't UTF-8, or in a code page with multibyte characters a
            // damaged one.
            throw winrt::hresult_error(HRESULT_FROM_WIN32(ERROR_NO_UNICODE_TRANSLATION),
                GetACP() == CP_UTF8
                    ? L"It isn't UTF-8, UTF-16 or ANSI text, which on this PC is UTF-8, so some of its bytes can't be read. It isn't opened, as saving it would change them."
                    : L"It has bytes that aren't valid UTF-8, UTF-16 or ANSI text, so it's damaged or isn't text. It isn't opened, as saving it would change them.");
        }

        // The editor can't hold NUL characters, so text after one could be lost, and saving would then cut the
        // file short. Files with them are binary, or in an encoding that isn't recognized.
        if (result.Text.find(L'\0') != std::wstring::npos)
        {
            throw winrt::hresult_error(HRESULT_FROM_WIN32(ERROR_BAD_FORMAT),
                L"It contains NUL characters, so it looks like a binary file rather than text. It isn't opened, as saving it could damage it.");
        }

        result.Eol = DetectLineEnding(result.Text, result.MixedEol);
        result.Text = NormalizeLineBreaks(result.Text);
        return result;
    }

    void Save(std::wstring const& path, std::wstring_view text, TextEncoding encoding, LineEnding eol)
    {
        std::wstring converted = ConvertLineBreaks(text, eol);

        std::string bytes;
        switch (encoding)
        {
        case TextEncoding::Utf8Bom:
            bytes = "\xEF\xBB\xBF";
            bytes += Encode(CP_UTF8, converted);
            break;
        case TextEncoding::Utf8:
            bytes = Encode(CP_UTF8, converted);
            break;
        case TextEncoding::Utf16LE:
            bytes = "\xFF\xFE";
            AppendUtf16(bytes, converted, false);
            break;
        case TextEncoding::Utf16BE:
            bytes = "\xFE\xFF";
            AppendUtf16(bytes, converted, true);
            break;
        case TextEncoding::Ansi:
            bytes = Encode(CP_ACP, converted);
            break;
        default:
            // Never write an empty file in place of one whose encoding isn't known.
            throw winrt::hresult_error(E_INVALIDARG, L"Its encoding isn't one RadPad knows. Choose one with the encoding button on the status bar.");
        }

        if (!SaveByReplacing(path, bytes))
        {
            SaveInPlace(path, bytes);
        }
    }
}
