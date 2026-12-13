#pragma once

// Syntax highlighting: language definitions loaded from JSON files, language detection, and a
// lightweight tokenizer that assigns a token kind to every character. Text uses '\r' as its only
// line break, as in the editor.
namespace syntax
{
    // Index into the loaded languages. Plain text is always 0.
    using LanguageId = int;
    constexpr LanguageId PlainText = 0;

    enum class TokenKind : uint8_t
    {
        Plain,
        Comment,
        Keyword,
        Type,
        String,
        Number,
        Preprocessor,
        Tag,
        Attribute,
        Variable,
        Property,
        Macro,
        Bracket1, // rainbow brackets: the nesting depth, cycling through three colours
        Bracket2,
        Bracket3,
        Escape,  // an escape sequence in a string, such as \n or \x41
        // Text coloured by ANSI escape codes (the "ansi" tokenizer), in the order of the codes: 30 to 37,
        // then 90 to 97 for the bright colours.
        AnsiBlack,
        AnsiRed,
        AnsiGreen,
        AnsiYellow,
        AnsiBlue,
        AnsiMagenta,
        AnsiCyan,
        AnsiWhite,
        AnsiBrightBlack,
        AnsiBrightRed,
        AnsiBrightGreen,
        AnsiBrightYellow,
        AnsiBrightBlue,
        AnsiBrightMagenta,
        AnsiBrightCyan,
        AnsiBrightWhite,
        Unknown, // never produced by Classify; marks text whose colour hasn't been applied yet
    };

    // Longer documents are shown as plain text to keep typing responsive.
    constexpr size_t MaxHighlightLength = 1'000'000;

    // Replaces the loaded languages with the *.json definitions in each folder, in order. A definition
    // with the same name as an earlier one replaces it, so later folders override earlier ones.
    // Returns a message for each file that couldn't be loaded.
    std::vector<std::wstring> LoadLanguages(std::vector<std::wstring> const& folders);

    int LanguageCount();
    std::wstring_view LanguageName(LanguageId language);
    LanguageId FindLanguage(std::wstring_view name); // PlainText if not found
    LanguageId LanguageFromPath(std::wstring_view path);

    // File name patterns for a language, for file dialog filters: "*.ext" for each extension, then
    // any whole file names. Empty for Plain text and for languages that list neither.
    std::vector<std::wstring> LanguagePatterns(LanguageId language);

    // Whether the language colours text by the ANSI escape codes in it (the "ansi" tokenizer).
    bool UsesAnsiColors(LanguageId language);

    // Resizes kinds to text.size() and sets the token kind of every character. With rainbowBrackets,
    // brackets in code are coloured by nesting depth (Bracket1 to Bracket3).
    void Classify(LanguageId language, std::wstring_view text, std::vector<TokenKind>& kinds, bool rainbowBrackets);
}
