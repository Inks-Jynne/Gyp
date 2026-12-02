#pragma once
#include "core/Types.h"

#include <string>

namespace tb {

enum class LaunchOutcome { Ok, Cancelled, Failed };

// link items run their private .lnk copy, path items run their target (7.2).
LaunchOutcome LaunchItem(const Item& item, const std::wstring& linkCopyPath, bool asAdmin,
                         std::wstring* errorText);

// "Open file location": selects the target in Explorer. False when it cannot.
bool OpenContainingFolder(const std::wstring& target);

} // namespace tb
