#pragma once
#include <windows.h>

#include <string>

namespace tb::platform {

// Background download of a release asset, polled by the UI once per frame.
// The file lands in the user's Downloads folder (or %TEMP% when that is not
// available); nothing is executed or extracted.
void StartUpdateDownload(const std::wstring& url, const std::wstring& fileName);

bool UpdateDownloadActive();      // a transfer is running
bool UpdateDownloadFinished();    // finished successfully (sticky)
bool UpdateDownloadFailed();      // finished with an error (sticky)
float UpdateDownloadProgress();   // 0..1, or -1 while the size is unknown
long long UpdateDownloadReceived();  // bytes written so far
std::wstring UpdateDownloadPath();   // saved file, once finished
std::wstring UpdateDownloadError();  // failure text
void ClearUpdateDownload();

} // namespace tb::platform
