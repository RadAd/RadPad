#include "pch.h"
#include "MainWindowHelpers.h"
#include "DefaultSettingsDialog.xaml.h"
#include "FontDialog.xaml.h"
#include <winrt/Windows.Storage.Streams.h>

// Dialogs: messages, Go to line, font, default settings, and About. The font and default settings dialogs are
// laid out in their own XAML files (FontDialog.xaml, DefaultSettingsDialog.xaml).
namespace winrt::RadPad::implementation
{
    IAsyncOperation<ContentDialogResult> MainWindow::ShowDialogAsync(ContentDialog dialog)
    {
        // Only one ContentDialog can be open per window, so one asked for while another is open (a save prompt
        // from the title bar's close button, say, or a message about a file forwarded from Explorer) waits for
        // it to close, rather than being taken as cancelled.
        auto strong = get_strong();
        apartment_context ui;
        while (m_dialogOpen)
        {
            co_await resume_after(std::chrono::milliseconds(100));
            co_await ui;
            if (m_closed)
            {
                co_return ContentDialogResult::None;
            }
        }

        m_dialogOpen = true;
        auto result = ContentDialogResult::None;
        try
        {
            dialog.XamlRoot(Content().XamlRoot());
            dialog.Style(Application::Current().Resources().Lookup(box_value(L"DefaultContentDialogStyle")).as<Microsoft::UI::Xaml::Style>());
            dialog.RequestedTheme(RootGrid().ActualTheme());
            result = co_await dialog.ShowAsync();
        }
        catch (hresult_error const&)
        {
        }
        m_dialogOpen = false;
        co_return result;
    }

    fire_and_forget MainWindow::ShowMessageAsync(hstring title, hstring message)
    {
        auto strong = get_strong();
        ContentDialog dialog;
        dialog.Title(box_value(title));
        TextBlock content;
        content.Text(message);
        content.TextWrapping(TextWrapping::Wrap);
        dialog.Content(content);
        dialog.CloseButtonText(L"OK");
        dialog.DefaultButton(ContentDialogButton::Close);
        co_await ShowDialogAsync(dialog);
    }

    fire_and_forget MainWindow::GoToLineAsync()
    {
        auto doc = CurrentDocument();
        if (!doc)
        {
            co_return;
        }

        auto strong = get_strong();
        auto text = EditorText(doc->Editor);
        int lineCount = LineCount(text);
        int currentLine = LineColumnAt(text, SelectionStart(doc->Editor)).first;

        NumberBox lineBox;
        lineBox.Header(box_value(L"Line number"));
        lineBox.Minimum(1);
        lineBox.Maximum(lineCount);
        lineBox.Value(currentLine);
        lineBox.SpinButtonPlacementMode(NumberBoxSpinButtonPlacementMode::Inline);
        lineBox.Loaded([weakBox = make_weak(lineBox)](auto&&, auto&&)
        {
            if (auto box = weakBox.get())
            {
                box.Focus(FocusState::Programmatic);
            }
        });

        ContentDialog dialog;
        dialog.Title(box_value(L"Go to line"));
        dialog.Content(lineBox);
        dialog.PrimaryButtonText(L"Go to");
        dialog.CloseButtonText(L"Cancel");
        dialog.DefaultButton(ContentDialogButton::Primary);

        if (co_await ShowDialogAsync(dialog) != ContentDialogResult::Primary || std::isnan(lineBox.Value()))
        {
            co_return;
        }

        int line = std::clamp(static_cast<int>(lineBox.Value()), 1, lineCount);
        SelectAndReveal(doc->Editor, doc->ScrollViewer, IndexOfLine(EditorText(doc->Editor), line), 0);
        FocusEditor(doc);
    }

    fire_and_forget MainWindow::ChooseFontAsync()
    {
        // The dialog is laid out in FontDialog.xaml.
        auto strong = get_strong();
        FontDialog::Font current{ m_fontFamily, m_fontBold, m_fontItalic, m_fontPoints };
        auto dialog = make_self<FontDialog>();
        dialog->Show(current, GetSystemFontFamilies());
        if (co_await ShowDialogAsync(dialog.as<ContentDialog>()) != ContentDialogResult::Primary)
        {
            co_return;
        }

        auto font = dialog->Read(current);
        m_fontFamily = font.Family;
        m_fontBold = font.Bold;
        m_fontItalic = font.Italic;
        m_fontPoints = font.Points;
        UpdateFontMetrics();
        ApplyEditorSettingsToAll();
        UpdateWhitespaceAvailability();
        SaveSettings();
    }

    fire_and_forget MainWindow::EditDefaultSettingsAsync()
    {
        // The dialog is laid out in DefaultSettingsDialog.xaml.
        auto strong = get_strong();
        DefaultSettingsDialog::Values current{ m_defaults, m_defaultEncoding, m_defaultEol };
        auto dialog = make_self<DefaultSettingsDialog>();
        dialog->Show(current);
        if (auto doc = CurrentDocument())
        {
            dialog->SetCurrentTab({ doc->Settings, doc->Encoding, doc->Eol });
        }
        if (co_await ShowDialogAsync(dialog.as<ContentDialog>()) != ContentDialogResult::Primary)
        {
            co_return;
        }

        auto values = dialog->Read(current);
        m_defaults = values.Settings;
        m_defaultEncoding = values.Encoding;
        m_defaultEol = values.Eol;
        SaveSettings();
    }

    namespace
    {
        // The app icon from RadPad.rc at size x size pixels, for showing in XAML. Empty if it can't be loaded.
        Microsoft::UI::Xaml::Media::Imaging::WriteableBitmap AppIconBitmap(int size)
        {
            // Not LR_SHARED: the size isn't a system metric, so a fresh icon is loaded and destroyed here.
            auto icon = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, size, size, 0));
            if (!icon)
            {
                return nullptr;
            }

            // Draw it into a 32-bit top-down DIB, which keeps the icon's alpha channel (premultiplied, as
            // WriteableBitmap wants it).
            BITMAPINFO info{};
            info.bmiHeader.biSize = sizeof(info.bmiHeader);
            info.bmiHeader.biWidth = size;
            info.bmiHeader.biHeight = -size;
            info.bmiHeader.biPlanes = 1;
            info.bmiHeader.biBitCount = 32;
            info.bmiHeader.biCompression = BI_RGB;
            void* bits = nullptr;
            HDC dc = CreateCompatibleDC(nullptr);
            HBITMAP dib = dc ? CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
            Microsoft::UI::Xaml::Media::Imaging::WriteableBitmap bitmap{ nullptr };
            if (dib && bits)
            {
                auto old = SelectObject(dc, dib);
                DrawIconEx(dc, 0, 0, icon, size, size, 0, nullptr, DI_NORMAL);
                GdiFlush();
                SelectObject(dc, old);

                bitmap = Microsoft::UI::Xaml::Media::Imaging::WriteableBitmap(size, size);
                uint8_t* out = bitmap.PixelBuffer().data();
                auto const* in = static_cast<uint8_t const*>(bits);
                size_t const count = static_cast<size_t>(size) * size * 4;
                std::copy(in, in + count, out);
                // An icon without an alpha channel draws with alpha 0 everywhere: make it opaque.
                bool anyAlpha = false;
                for (size_t i = 3; i < count && !anyAlpha; i += 4)
                {
                    anyAlpha = out[i] != 0;
                }
                if (!anyAlpha)
                {
                    for (size_t i = 3; i < count; i += 4)
                    {
                        out[i] = 255;
                    }
                }
                bitmap.Invalidate();
            }
            if (dib)
            {
                DeleteObject(dib);
            }
            if (dc)
            {
                DeleteDC(dc);
            }
            DestroyIcon(icon);
            return bitmap;
        }

        constexpr wchar_t const* BuildArchitecture()
        {
#if defined(_M_ARM64)
            return L"ARM64";
#elif defined(_M_X64)
            return L"x64";
#elif defined(_M_IX86)
            return L"x86";
#else
            return L"unknown";
#endif
        }
    }

    fire_and_forget MainWindow::ShowAboutAsync()
    {
        auto strong = get_strong();
        auto resources = Application::Current().Resources();

        // The icon, beside the name, version and description.
        StackPanel header;
        header.Orientation(Orientation::Horizontal);
        header.Spacing(16);

        constexpr double iconSize = 64;
        auto root = Content().XamlRoot();
        double scale = root ? root.RasterizationScale() : 1.0;
        if (auto bitmap = AppIconBitmap(static_cast<int>(std::lround(iconSize * scale))))
        {
            Image icon;
            icon.Source(bitmap);
            icon.Width(iconSize);
            icon.Height(iconSize);
            icon.VerticalAlignment(VerticalAlignment::Top);
            header.Children().Append(icon);
        }

        StackPanel text;
        text.Spacing(2);
        text.VerticalAlignment(VerticalAlignment::Center);

        TextBlock name;
        name.Text(L"RadPad");
        name.Style(resources.Lookup(box_value(L"SubtitleTextBlockStyle")).as<Microsoft::UI::Xaml::Style>());
        text.Children().Append(name);

        TextBlock version;
        version.Text(std::format(L"Version " RADPAD_VERSION_STRING L" ({})", BuildArchitecture()));
        version.IsTextSelectionEnabled(true);
        text.Children().Append(version);

        TextBlock description;
        description.Text(L"A tabbed Notepad clone built with WinUI 3 and C++/WinRT.");
        description.TextWrapping(TextWrapping::Wrap);
        description.Foreground(resources.Lookup(box_value(L"TextFillColorSecondaryBrush")).as<Brush>());
        text.Children().Append(description);

        header.Children().Append(text);

        // Links, opened in the default browser. Indented to line up with the text beside the icon.
        StackPanel links;
        links.Orientation(Orientation::Horizontal);
        links.Margin(Thickness{ header.Children().Size() > 1 ? iconSize + 16 - 4 : -4, 8, 0, 0 });
        auto addLink = [&](wchar_t const* label, wchar_t const* url)
        {
            HyperlinkButton link;
            link.Content(box_value(label));
            link.Padding(Thickness{ 4, 2, 4, 2 });
            std::wstring target = url;
            link.Click([this, target](auto&&, auto&&)
            {
                ShellExecuteW(WindowHandle(), L"open", target.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            });
            links.Children().Append(link);
        };
        addLink(L"Project page", L"https://github.com/RadAd/RadPad");
        addLink(L"Releases", L"https://github.com/RadAd/RadPad/releases");

        StackPanel content;
        content.MinWidth(360);
        content.Children().Append(header);
        content.Children().Append(links);

        ContentDialog dialog;
        dialog.Title(box_value(L"About RadPad"));
        dialog.Content(content);
        dialog.CloseButtonText(L"OK");
        dialog.DefaultButton(ContentDialogButton::Close);
        co_await ShowDialogAsync(dialog);
    }
}
