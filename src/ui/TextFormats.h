#pragma once
#include <dwrite.h>
#include <wrl/client.h>

#include <string>

namespace tb {

// The UI face, installed as two single-weight families on Windows.
// \u971e\u9e6c975\u5706\u4f53 = 霞鹜975圆体
inline constexpr const wchar_t* kUiFontFamily = L"\u971e\u9e6c975\u5706\u4f53SC";  // 霞鹜975圆体SC
inline constexpr const wchar_t* kUiFontFamilyFallback = L"\u971e\u9e6c975\u5706\u4f53";

// Device-independent text formats, rebuilt whenever the DPI changes.
// The family that was actually resolved at startup (empty before Create()).
const std::wstring& CurrentUiFamily();

// The same product face as GDI knows it. The font installs one family per
// weight (e.g. "霞鹜975圆体SC 400W"), so the DirectWrite family name does not
// match; a miss silently falls back to a system face, which is why the dialog
// controls used to render in the wrong font.
std::wstring UiFontFaceForGdi();

struct TextFormats {
    Microsoft::WRL::ComPtr<IDWriteTextFormat> caption;   // window title
    Microsoft::WRL::ComPtr<IDWriteTextFormat> category;  // sidebar rows
    Microsoft::WRL::ComPtr<IDWriteTextFormat> item;      // grid labels
    Microsoft::WRL::ComPtr<IDWriteTextFormat> hint;      // empty state

    bool Create(IDWriteFactory* factory, float scale);
    void Reset();
};

} // namespace tb
