#include "Theme.h"

#include <windows.h>

namespace tb {
namespace {

bool ReadDword(HKEY root, const wchar_t* subKey, const wchar_t* value, DWORD& out) {
    HKEY key = nullptr;
    if (::RegOpenKeyExW(root, subKey, 0, KEY_READ, &key) != ERROR_SUCCESS) return false;
    DWORD size = sizeof(DWORD);
    DWORD type = 0;
    const LONG result = ::RegQueryValueExW(key, value, nullptr, &type,
                                           reinterpret_cast<LPBYTE>(&out), &size);
    ::RegCloseKey(key);
    return result == ERROR_SUCCESS && type == REG_DWORD;
}

} // namespace

D2D1_COLOR_F ColorFromHex(unsigned int rgb, float alpha) {
    return D2D1::ColorF(static_cast<float>((rgb >> 16) & 0xFF) / 255.0f,
                        static_cast<float>((rgb >> 8) & 0xFF) / 255.0f,
                        static_cast<float>(rgb & 0xFF) / 255.0f, alpha);
}

D2D1_COLOR_F ColorWithAlpha(const D2D1_COLOR_F& color, float alpha) {
    return D2D1::ColorF(color.r, color.g, color.b, alpha);
}

bool Theme::SystemPrefersDark() {
    DWORD appsUseLightTheme = 1;
    if (ReadDword(HKEY_CURRENT_USER,
                  L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                  L"AppsUseLightTheme", appsUseLightTheme)) {
        return appsUseLightTheme == 0;
    }
    return false;
}

Theme Theme::Detect(int mode, int style) {
    Theme theme;
    theme.dark = (mode == 1) ? false : (mode == 2) ? true : SystemPrefersDark();
    theme.glass = (style >= 1 && style <= 3);
    theme.lavender = (style == 2);
    theme.jelly = (style == 3);

    if (theme.dark) {
        theme.windowBackground = ColorFromHex(0x1F1F21);
        theme.sidebarBackground = theme.windowBackground;
        theme.text = ColorFromHex(0xEDEDEF);
        theme.textSecondary = ColorFromHex(0x9A9AA3);
        theme.hover = ColorFromHex(0xFFFFFF, 0.08f);
        theme.selected = ColorFromHex(0xFFFFFF, 0.12f);
        theme.iconPlaceholder = ColorFromHex(0xFFFFFF, 0.08f);
        theme.scrollThumb = ColorFromHex(0xFFFFFF, 0.18f);
        theme.inputBackground = ColorFromHex(0x2B2B30);
        theme.menuBackground = ColorFromHex(0x26262A);
        theme.menuFill = ColorFromHex(0x26262A, 0.97f);  // used by floating panels
        theme.menuBorder = ColorFromHex(0xFFFFFF, 0.12f);
        theme.danger = ColorFromHex(0xFF8A8A);
    } else {
        theme.windowBackground = ColorFromHex(0xF7F7F8);
        theme.sidebarBackground = theme.windowBackground;
        theme.text = ColorFromHex(0x1B1B1F);
        theme.textSecondary = ColorFromHex(0x6B6B73);
        theme.hover = ColorFromHex(0x000000, 0.06f);
        theme.selected = ColorFromHex(0x000000, 0.09f);
        theme.iconPlaceholder = ColorFromHex(0x000000, 0.06f);
        theme.scrollThumb = ColorFromHex(0x000000, 0.22f);
        theme.inputBackground = ColorFromHex(0xFFFFFF);
        theme.menuBackground = ColorFromHex(0xFFFFFF);
        theme.menuFill = ColorFromHex(0xFFFFFF, 0.97f);  // used by floating panels
        theme.menuBorder = ColorFromHex(0x000000, 0.10f);
        theme.danger = ColorFromHex(0xC42B1C);
    }

    if (theme.glass) {
        // 弥散玻璃: a soft, slightly cool base with three large low-saturation
        // light blobs, a translucent slab for the category rail and tiles that
        // stay readable on top of the gradient.
        if (theme.dark) {
            theme.windowBackground = ColorFromHex(0x13161D);
            theme.sidebarBackground = theme.windowBackground;
            theme.text = ColorFromHex(0xE9ECF2);
            theme.textSecondary = ColorFromHex(0x93A0B4);
            theme.hover = ColorFromHex(0xFFFFFF, 0.06f);
            theme.selected = ColorFromHex(0xFFFFFF, 0.10f);
            theme.iconPlaceholder = ColorFromHex(0xFFFFFF, 0.07f);
            theme.scrollThumb = ColorFromHex(0xFFFFFF, 0.28f);
            theme.inputBackground = ColorFromHex(0x232833);
            theme.menuBackground = ColorFromHex(0x1B1F27);
            theme.menuBorder = ColorFromHex(0xFFFFFF, 0.14f);
            theme.danger = ColorFromHex(0xFF8A8A);

            theme.blobBlue = ColorFromHex(0x3E5F92, 0.42f);
            theme.blobViolet = ColorFromHex(0x4A3C6E, 0.38f);
            theme.blobCyan = ColorFromHex(0x2C5A5E, 0.30f);
            theme.glassFill = ColorFromHex(0xFFFFFF, 0.05f);
            theme.glassStroke = ColorFromHex(0xFFFFFF, 0.12f);
            theme.glassSheen = ColorFromHex(0xFFFFFF, 0.20f);
            theme.tileHover = ColorFromHex(0xFFFFFF, 0.08f);
            theme.tilePress = ColorFromHex(0xFFFFFF, 0.14f);
            theme.menuFill = ColorFromHex(0x1B1F27, 0.97f);
        } else {
            theme.windowBackground = ColorFromHex(0xF3F6FB);
            theme.sidebarBackground = theme.windowBackground;
            theme.text = ColorFromHex(0x1A1F2A);
            theme.textSecondary = ColorFromHex(0x5D687A);
            theme.hover = ColorFromHex(0x1A2A44, 0.05f);
            theme.selected = ColorFromHex(0xFFFFFF, 0.55f);
            theme.iconPlaceholder = ColorFromHex(0x1A2A44, 0.05f);
            theme.scrollThumb = ColorFromHex(0x1A2A44, 0.26f);
            theme.inputBackground = ColorFromHex(0xFFFFFF);
            theme.menuBackground = ColorFromHex(0xFFFFFF);
            theme.menuBorder = ColorFromHex(0x1A2A44, 0.08f);
            theme.danger = ColorFromHex(0xC42B1C);

            theme.blobBlue = ColorFromHex(0x9EC0EC, 0.26f);
            theme.blobViolet = ColorFromHex(0xC2B2E6, 0.24f);
            theme.blobCyan = ColorFromHex(0xA8E2E0, 0.16f);
            theme.glassFill = ColorFromHex(0xFFFFFF, 0.22f);
            theme.glassStroke = ColorFromHex(0xFFFFFF, 0.55f);
            theme.glassSheen = ColorFromHex(0xFFFFFF, 0.85f);
            // A cool, quiet tile instead of a bright white card: on pale glass a
            // white tile framed round transparent icons like a thick white edge.
            theme.tileHover = ColorFromHex(0x7C9BC4, 0.20f);
            theme.tilePress = ColorFromHex(0x6B8DBB, 0.30f);
            theme.menuFill = ColorFromHex(0xFBFCFE, 0.96f);
            theme.glassReflection = ColorFromHex(0xFFFFFF, 0.55f);
        }
    }

    if (theme.lavender) {
        // 冰浅紫 · 液态玻璃: reads as ice white at first glance, with the lilac
        // only showing at the lower right, along the glass edges and behind the
        // selection. Icons and text stay the clearest elements on screen.
        theme.glass = true;
        if (theme.dark) {
            theme.windowBackground = ColorFromHex(0x141225);
            theme.sidebarBackground = theme.windowBackground;
            theme.text = ColorFromHex(0xEDEAF7);
            theme.textSecondary = ColorFromHex(0x9E97B8);
            theme.hover = ColorFromHex(0xFFFFFF, 0.06f);
            theme.selected = ColorFromHex(0xD9C8FF, 0.16f);
            theme.iconPlaceholder = ColorFromHex(0xFFFFFF, 0.07f);
            theme.scrollThumb = ColorFromHex(0xD9C8FF, 0.30f);
            theme.inputBackground = ColorFromHex(0x221E38);
            theme.menuBackground = ColorFromHex(0x1B1830);
            theme.menuBorder = ColorFromHex(0xE0D6FF, 0.16f);
            theme.danger = ColorFromHex(0xFF9C9C);
            theme.accent = ColorFromHex(0xB8A0FF);

            theme.blobBlue = ColorFromHex(0x2B3A66, 0.42f);
            theme.blobCyan = ColorFromHex(0x22405E, 0.30f);
            theme.blobViolet = ColorFromHex(0x4B3A78, 0.46f);
            theme.glassFill = ColorFromHex(0xFFFFFF, 0.055f);
            theme.glassStroke = ColorFromHex(0xD9C8FF, 0.20f);
            theme.glassSheen = ColorFromHex(0xFFFFFF, 0.22f);
            theme.glassReflection = ColorFromHex(0xB79CFF, 0.20f);
            theme.tileHover = ColorFromHex(0xC3B0FF, 0.14f);
            theme.tilePress = ColorFromHex(0xC3B0FF, 0.22f);
            theme.menuFill = ColorFromHex(0x1B1830, 0.97f);
        } else {
            theme.windowBackground = ColorFromHex(0xF8FAFF);
            theme.sidebarBackground = theme.windowBackground;
            theme.text = ColorFromHex(0x3A3450);
            theme.textSecondary = ColorFromHex(0x6E6788);
            theme.hover = ColorFromHex(0x6B5BA8, 0.06f);
            theme.selected = ColorFromHex(0xFFFFFF, 0.62f);
            theme.iconPlaceholder = ColorFromHex(0x6B5BA8, 0.06f);
            theme.scrollThumb = ColorFromHex(0x6B5BA8, 0.26f);
            theme.inputBackground = ColorFromHex(0xFAF9FD);
            theme.menuBackground = ColorFromHex(0xFDFCFF);
            theme.menuBorder = ColorFromHex(0x6B5BA8, 0.10f);
            theme.danger = ColorFromHex(0xC4304A);
            theme.accent = ColorFromHex(0x8064BD);

            // Ice white upper left -> pale ice blue -> lavender lower right.
            theme.blobBlue = ColorFromHex(0xEAF1FF, 0.85f);
            theme.blobCyan = ColorFromHex(0xDFE9FF, 0.55f);
            theme.blobViolet = ColorFromHex(0xE3D8FA, 0.80f);
            theme.glassFill = ColorFromHex(0xFFFFFF, 0.26f);
            theme.glassStroke = ColorFromHex(0xFFFFFF, 0.70f);
            theme.glassSheen = ColorFromHex(0xFFFFFF, 0.90f);
            theme.glassReflection = ColorFromHex(0xCDB8F5, 0.45f);
            theme.tileHover = ColorFromHex(0xEFE6FF, 0.72f);
            theme.tilePress = ColorFromHex(0xE3D3FF, 0.85f);
            theme.menuFill = ColorFromHex(0xFDFBFF, 0.97f);
        }
    }

    if (theme.jelly) {
        // 冰果冻 · Iced Jelly: a very pale pink-lilac aurora ground, with the
        // selection and the buttons drawn as translucent jelly with real
        // thickness - bright inner highlight on top, tinted reflection below.
        if (theme.dark) {
            theme.windowBackground = ColorFromHex(0x14121F);
            theme.sidebarBackground = theme.windowBackground;
            theme.text = ColorFromHex(0xF3EEF9);
            theme.textSecondary = ColorFromHex(0xA79FBD);
            theme.hover = ColorFromHex(0xFFFFFF, 0.06f);
            theme.selected = ColorFromHex(0xF0A0C8, 0.16f);
            theme.iconPlaceholder = ColorFromHex(0xFFFFFF, 0.07f);
            theme.scrollThumb = ColorFromHex(0xF0A0C8, 0.28f);
            theme.inputBackground = ColorFromHex(0x201B31);
            theme.menuBackground = ColorFromHex(0x1C1830);
            theme.menuBorder = ColorFromHex(0xF5B6D2, 0.16f);
            theme.danger = ColorFromHex(0xFF9C9C);
            theme.accent = ColorFromHex(0xF0A0C8);

            theme.blobBlue = ColorFromHex(0x2B2350, 0.55f);
            theme.blobCyan = ColorFromHex(0x4A2545, 0.45f);
            theme.blobViolet = ColorFromHex(0x332A55, 0.50f);
            theme.glassFill = ColorFromHex(0xFFFFFF, 0.05f);
            theme.glassStroke = ColorFromHex(0xF5B6D2, 0.18f);
            theme.glassSheen = ColorFromHex(0xFFFFFF, 0.22f);
            theme.glassReflection = ColorFromHex(0xE07BA8, 0.18f);
            theme.tileHover = ColorFromHex(0xF0A0C8, 0.12f);
            theme.tilePress = ColorFromHex(0xF0A0C8, 0.20f);
            theme.menuFill = ColorFromHex(0x1C1830, 0.97f);

            theme.jellyTop = ColorFromHex(0xF7B9D6, 0.26f);
            theme.jellyBottom = ColorFromHex(0xC77FA6, 0.14f);
            theme.jellyEdge = ColorFromHex(0xF5B6D2, 0.30f);
            theme.jellyGlow = ColorFromHex(0xF072B0, 0.16f);
            theme.jellyShadow = ColorFromHex(0x000000, 0.34f);
            theme.jellyBtnTop = ColorFromHex(0xF8BCDA, 0.42f);
            theme.jellyBtnBottom = ColorFromHex(0xC9799F, 0.26f);
            theme.jellyTile = ColorFromHex(0xF0A0C8, 0.10f);
        } else {
            theme.windowBackground = ColorFromHex(0xFFF0F5);
            theme.sidebarBackground = theme.windowBackground;
            theme.text = ColorFromHex(0x2A1E33);
            theme.textSecondary = ColorFromHex(0x6B5A78);
            theme.hover = ColorFromHex(0xB4237A, 0.05f);
            theme.selected = ColorFromHex(0xFBCFE8, 0.70f);
            theme.iconPlaceholder = ColorFromHex(0xB4237A, 0.05f);
            theme.scrollThumb = ColorFromHex(0xB4237A, 0.22f);
            theme.inputBackground = ColorFromHex(0xFFFFFF, 0.72f);
            theme.menuBackground = ColorFromHex(0xFFFBFD);
            theme.menuBorder = ColorFromHex(0xB4237A, 0.10f);
            theme.danger = ColorFromHex(0xB42336);
            theme.accent = ColorFromHex(0xEC4899);

            // Pale pink upper left -> peach -> lavender lower right.
            theme.blobBlue = ColorFromHex(0xFFE1EC, 0.80f);
            theme.blobCyan = ColorFromHex(0xFFE8E0, 0.55f);
            theme.blobViolet = ColorFromHex(0xE6E6FA, 0.85f);
            theme.glassFill = ColorFromHex(0xFFFFFF, 0.22f);
            theme.glassStroke = ColorFromHex(0xFFFFFF, 0.62f);
            theme.glassSheen = ColorFromHex(0xFFFFFF, 0.92f);
            theme.glassReflection = ColorFromHex(0xF9A8D4, 0.45f);
            theme.tileHover = ColorFromHex(0xFBCFE8, 0.55f);
            theme.tilePress = ColorFromHex(0xF9A8D4, 0.70f);
            theme.menuFill = ColorFromHex(0xFFFBFD, 0.97f);

            theme.jellyTop = ColorFromHex(0xFBCFE8, 0.88f);
            theme.jellyBottom = ColorFromHex(0xF9A8D4, 0.52f);
            theme.jellyEdge = ColorFromHex(0xF472B6, 0.42f);
            theme.jellyGlow = ColorFromHex(0xF472B6, 0.26f);
            theme.jellyShadow = ColorFromHex(0x1F2687, 0.18f);
            theme.jellyBtnTop = ColorFromHex(0xFBCFE8, 0.95f);
            theme.jellyBtnBottom = ColorFromHex(0xEC4899, 0.78f);
            theme.jellyTile = ColorFromHex(0xFBCFE8, 0.50f);
        }
        return theme;
    }

    // 冰浅紫 carries its own accent: buttons, focus rings and the sidebar marker
    // must stay lilac instead of flipping to the system blue.
    if (theme.lavender) return theme;

    // System accent colour; falls back to the brand blue.
    DWORD accentMenu = 0;
    if (ReadDword(HKEY_CURRENT_USER,
                  L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent",
                  L"AccentColorMenu", accentMenu) &&
        (accentMenu & 0x00FFFFFF) != 0) {
        // Stored as 0xAABBGGRR.
        const unsigned int r = accentMenu & 0xFF;
        const unsigned int g = (accentMenu >> 8) & 0xFF;
        const unsigned int b = (accentMenu >> 16) & 0xFF;
        theme.accent = D2D1::ColorF(static_cast<float>(r) / 255.0f,
                                   static_cast<float>(g) / 255.0f,
                                   static_cast<float>(b) / 255.0f, 1.0f);
    } else {
        theme.accent = ColorFromHex(0x3B7BF6);
    }
    return theme;
}

} // namespace tb
