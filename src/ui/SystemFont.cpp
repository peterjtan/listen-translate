#include "ui/SystemFont.h"

#ifdef _WIN32
#include <winrt/Windows.Globalization.Fonts.h>
#endif

namespace ui {

#ifdef _WIN32

std::string systemFontFor(const std::string& languageTag) {
    try {
        winrt::Windows::Globalization::Fonts::LanguageFontGroup fonts(
            winrt::to_hstring(languageTag)
        );
        return winrt::to_string(fonts.UITextFont().FontFamily());
    } catch (const winrt::hresult_error&) {
        return ""; // not a language Windows knows
    }
}

#else

std::string systemFontFor(const std::string&) {
    return ""; // Slint's default font already finds the right fonts here
}

#endif

} // namespace ui
