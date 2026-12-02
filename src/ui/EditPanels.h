#pragma once
#include <windows.h>
#include <dwrite.h>

#include <string>
#include <vector>

#include "core/Types.h"
#include "ui/EditDialogs.h"
#include "ui/Theme.h"

namespace tb::ui {

// Themed replacements for the editors. The frame, labels and buttons are drawn
// with Direct2D in the current theme; the text fields are borderless EDIT
// children so IME input (Chinese) keeps working.
// Raises an open edit panel again after the user switches back to Gyp.
void BringEditPanelToFront();

bool EditLabelPanel(HWND owner, IDWriteFactory* dwrite, const Theme& theme, float scale,
                    const std::wstring& current, std::wstring& value);

// 「新建分类」: empty field, placeholder, 创建 button, refuses empty names.
bool CreateCategoryPanel(HWND owner, IDWriteFactory* dwrite, const Theme& theme, float scale,
                         std::wstring& value);

bool EditItemPanel(HWND owner, IDWriteFactory* dwrite, const Theme& theme, float scale,
                   const Item& item, ItemEditValues& values);

} // namespace tb::ui
