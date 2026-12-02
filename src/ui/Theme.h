#pragma once
#include <d2d1.h>

namespace tb {

// Every colour of the UI. Painting code never hard-codes a colour (4.2).
struct Theme {
    bool dark = false;
    bool glass = false;      // a translucent material is in use
    bool lavender = false;   // 冰浅紫 · 液态玻璃 (style 2)
    bool jelly = false;      // 冰果冻 · Iced Jelly (style 3)

    D2D1_COLOR_F windowBackground;
    D2D1_COLOR_F sidebarBackground;
    D2D1_COLOR_F text;
    D2D1_COLOR_F textSecondary;
    D2D1_COLOR_F hover;
    D2D1_COLOR_F selected;
    D2D1_COLOR_F accent;
    D2D1_COLOR_F iconPlaceholder;
    D2D1_COLOR_F scrollThumb;
    D2D1_COLOR_F inputBackground;  // inline rename field
    D2D1_COLOR_F menuBackground;   // context menu panel
    D2D1_COLOR_F menuBorder;       // context menu outline + separators
    D2D1_COLOR_F danger;           // destructive menu entries

    // ---- 弥散玻璃 material (used when glass == true) --------------------
    D2D1_COLOR_F blobBlue;    // mist blue, upper left
    D2D1_COLOR_F blobViolet;  // pale violet, lower right
    D2D1_COLOR_F blobCyan;    // icy cyan transition
    D2D1_COLOR_F glassFill;   // sidebar slab
    D2D1_COLOR_F glassStroke; // slab outline
    D2D1_COLOR_F glassSheen;      // soft edge highlight (top)
    D2D1_COLOR_F glassReflection; // warm tint along the bottom edge
    D2D1_COLOR_F tileHover;   // grid hover tile
    D2D1_COLOR_F tilePress;   // grid pressed tile
    D2D1_COLOR_F menuFill;    // opaque-enough menu panel

    // ---- 冰果冻 material (used when jelly == true) ----------------------
    D2D1_COLOR_F jellyTop;     // capsule gradient, upper stop
    D2D1_COLOR_F jellyBottom;  // capsule gradient, lower stop
    D2D1_COLOR_F jellyEdge;    // translucent pink rim
    D2D1_COLOR_F jellyGlow;    // soft pink halo behind the capsule
    D2D1_COLOR_F jellyShadow;  // floating shadow for menus and the undo bar
    D2D1_COLOR_F jellyBtnTop;  // primary button gradient, upper stop
    D2D1_COLOR_F jellyBtnBottom;
    D2D1_COLOR_F jellyTile;    // grid tile ground on hover

    // mode: 0 = follow the system, 1 = force light, 2 = force dark.
    // style: 0 = classic, 1 = 冰玻璃, 2 = 冰浅紫, 3 = 冰果冻.
    static Theme Detect(int mode = 0, int style = 0);
    static bool SystemPrefersDark();
};

D2D1_COLOR_F ColorFromHex(unsigned int rgb, float alpha = 1.0f);
D2D1_COLOR_F ColorWithAlpha(const D2D1_COLOR_F& color, float alpha);

} // namespace tb
