#include "TextFormats.h"

#include "app/DebugLog.h"

#include <string>

namespace tb {
namespace {

bool FamilyExists(IDWriteFactory* factory, const wchar_t* name) {
    Microsoft::WRL::ComPtr<IDWriteFontCollection> collection;
    if (FAILED(factory->GetSystemFontCollection(&collection, FALSE)) || !collection) return false;
    UINT32 index = 0;
    BOOL exists = FALSE;
    return SUCCEEDED(collection->FindFamilyName(name, &index, &exists)) && exists;
}

// Finds a family whose any localized name matches, then returns a name that
// FindFamilyName actually accepts (fonts often expose only a localized name).
bool FindFamilyBySubstring(IDWriteFactory* factory, const wchar_t* needle,
                           std::wstring& acceptedName) {
    Microsoft::WRL::ComPtr<IDWriteFontCollection> collection;
    if (FAILED(factory->GetSystemFontCollection(&collection, FALSE)) || !collection) return false;

    const UINT32 familyCount = collection->GetFontFamilyCount();
    for (UINT32 i = 0; i < familyCount; ++i) {
        Microsoft::WRL::ComPtr<IDWriteFontFamily> family;
        if (FAILED(collection->GetFontFamily(i, &family)) || !family) continue;
        Microsoft::WRL::ComPtr<IDWriteLocalizedStrings> names;
        if (FAILED(family->GetFamilyNames(&names)) || !names) continue;

        bool matches = false;
        const UINT32 nameCount = names->GetCount();
        for (UINT32 n = 0; n < nameCount && !matches; ++n) {
            wchar_t name[256] = {};
            if (SUCCEEDED(names->GetString(n, name, 256)) && ::wcsstr(name, needle)) matches = true;
        }
        if (!matches) continue;

        // Prefer the English name, then any name the system collection accepts.
        UINT32 englishIndex = 0;
        BOOL hasEnglish = FALSE;
        if (SUCCEEDED(names->FindLocaleName(L"en-us", &englishIndex, &hasEnglish)) && hasEnglish) {
            wchar_t name[256] = {};
            if (SUCCEEDED(names->GetString(englishIndex, name, 256)) &&
                FamilyExists(factory, name)) {
                acceptedName = name;
                return true;
            }
        }
        for (UINT32 n = 0; n < nameCount; ++n) {
            wchar_t name[256] = {};
            if (SUCCEEDED(names->GetString(n, name, 256)) && FamilyExists(factory, name)) {
                acceptedName = name;
                return true;
            }
        }
    }
    return false;
}

std::wstring PickUiFamily(IDWriteFactory* factory) {
    // Product font first (霞鹜975圆体 SC), then the Windows defaults.
    std::wstring family;
    if (FindFamilyBySubstring(factory, L"975", family)) return family;
    if (FamilyExists(factory, kUiFontFamily)) return kUiFontFamily;
    if (FamilyExists(factory, kUiFontFamilyFallback)) return kUiFontFamilyFallback;
    if (FamilyExists(factory, L"Segoe UI Variable Text")) return L"Segoe UI Variable Text";
    if (FamilyExists(factory, L"Segoe UI")) return L"Segoe UI";
    return L"Microsoft YaHei UI";
}

int CALLBACK GdiFaceProc(const LOGFONTW* logFont, const TEXTMETRICW*, DWORD, LPARAM param) {
    auto* out = reinterpret_cast<std::wstring*>(param);
    if (out->empty() && logFont && (::wcsstr(logFont->lfFaceName, L"975") ||
                                    ::wcsstr(logFont->lfFaceName, L"LXGW") ||
                                    ::wcsstr(logFont->lfFaceName, L"\u971e\u9e6c"))) {
        *out = logFont->lfFaceName;
    }
    return 1;
}

bool g_reportedFamily = false;
std::wstring g_resolvedFamily;

Microsoft::WRL::ComPtr<IDWriteTextFormat> MakeFormat(IDWriteFactory* factory,
                                                    const std::wstring& family, float sizePx,
                                                    DWRITE_TEXT_ALIGNMENT alignment,
                                                    DWRITE_WORD_WRAPPING wrapping) {
    Microsoft::WRL::ComPtr<IDWriteTextFormat> format;
    if (FAILED(factory->CreateTextFormat(family.c_str(), nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                         DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                         sizePx, L"zh-cn", &format))) {
        return nullptr;
    }
    format->SetTextAlignment(alignment);
    format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    format->SetWordWrapping(wrapping);
    return format;
}

} // namespace

bool TextFormats::Create(IDWriteFactory* factory, float scale) {
    if (!factory || scale <= 0.0f) return false;
    const std::wstring family = PickUiFamily(factory);
    g_resolvedFamily = family;
    if (debuglog::Enabled() && g_reportedFamily == false) {
        g_reportedFamily = true;
        wchar_t line[256] = {};
        ::swprintf(line, 256, L"ui font family = %s", family.c_str());
        debuglog::Line(line);
    }

    caption = MakeFormat(factory, family, 12.0f * scale, DWRITE_TEXT_ALIGNMENT_LEADING,
                         DWRITE_WORD_WRAPPING_NO_WRAP);
    category = MakeFormat(factory, family, 13.0f * scale, DWRITE_TEXT_ALIGNMENT_LEADING,
                          DWRITE_WORD_WRAPPING_NO_WRAP);
    item = MakeFormat(factory, family, 12.0f * scale, DWRITE_TEXT_ALIGNMENT_CENTER,
                      DWRITE_WORD_WRAPPING_WRAP);
    hint = MakeFormat(factory, family, 12.0f * scale, DWRITE_TEXT_ALIGNMENT_CENTER,
                      DWRITE_WORD_WRAPPING_NO_WRAP);
    if (caption) caption->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    if (category) category->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    if (hint) hint->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    // Uniform line height keeps the two-line label math deterministic.
    if (item) {
        item->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, 14.0f * scale, 11.0f * scale);
    }
    return caption && category && item && hint;
}

const std::wstring& CurrentUiFamily() { return g_resolvedFamily; }

std::wstring UiFontFaceForGdi() {
    static std::wstring cached;
    static bool done = false;
    if (done) return cached;
    done = true;

    HDC dc = ::GetDC(nullptr);
    if (dc) {
        LOGFONTW query{};
        query.lfCharSet = DEFAULT_CHARSET;
        ::EnumFontFamiliesExW(dc, &query, &GdiFaceProc, reinterpret_cast<LPARAM>(&cached), 0);
        ::ReleaseDC(nullptr, dc);
    }
    if (cached.empty()) {
        // Nothing matched: fall back to a face that certainly exists.
        cached = L"Microsoft YaHei UI";
    }
    return cached;
}

void TextFormats::Reset() {
    caption.Reset();
    category.Reset();
    item.Reset();
    hint.Reset();
}

} // namespace tb
