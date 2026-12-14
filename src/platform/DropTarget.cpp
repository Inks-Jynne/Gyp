#include "DropTarget.h"

#include <shellapi.h>
#include <shlobj.h>

namespace tb {

DropTarget::DropTarget(DropHost* host) : host_(host) {}

DropTarget::~DropTarget() = default;

IFACEMETHODIMP DropTarget::QueryInterface(REFIID riid, void** result) {
    if (!result) return E_POINTER;
    *result = nullptr;
    if (riid == IID_IUnknown || riid == IID_IDropTarget) {
        *result = static_cast<IDropTarget*>(this);
        AddRef();
        return S_OK;
    }
    return E_NOINTERFACE;
}

IFACEMETHODIMP_(ULONG) DropTarget::AddRef() { return static_cast<ULONG>(::InterlockedIncrement(&refCount_)); }

IFACEMETHODIMP_(ULONG) DropTarget::Release() {
    const LONG remaining = ::InterlockedDecrement(&refCount_);
    if (remaining == 0) delete this;
    return static_cast<ULONG>(remaining);
}

std::vector<std::wstring> DropTarget::ReadFileList(IDataObject* dataObject) {
    std::vector<std::wstring> paths;
    if (!dataObject) return paths;

    FORMATETC format{CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM medium{};
    if (FAILED(dataObject->GetData(&format, &medium))) return paths;

    if (HDROP drop = static_cast<HDROP>(::GlobalLock(medium.hGlobal))) {
        const UINT count = ::DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
        for (UINT i = 0; i < count; ++i) {
            const UINT length = ::DragQueryFileW(drop, i, nullptr, 0);
            if (length == 0) continue;
            std::wstring path(length + 1, L'\0');
            const UINT copied = ::DragQueryFileW(drop, i, path.data(), length + 1);
            if (copied == 0) continue;
            path.resize(copied);
            paths.push_back(std::move(path));
        }
        ::GlobalUnlock(medium.hGlobal);
    }
    ::ReleaseStgMedium(&medium);
    return paths;
}

IFACEMETHODIMP DropTarget::DragEnter(IDataObject* dataObject, DWORD, POINTL pt, DWORD* effect) {
    accepts_ = false;
    if (dataObject) {
        FORMATETC format{CF_HDROP, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
        accepts_ = dataObject->QueryGetData(&format) == S_OK;
    }
    const bool target = accepts_ && host_ && host_->OnDropDragOver(POINT{pt.x, pt.y});
    if (effect) *effect = target ? DROPEFFECT_LINK : DROPEFFECT_NONE;
    return S_OK;
}

IFACEMETHODIMP DropTarget::DragOver(DWORD, POINTL pt, DWORD* effect) {
    const bool target = accepts_ && host_ && host_->OnDropDragOver(POINT{pt.x, pt.y});
    if (effect) *effect = target ? DROPEFFECT_LINK : DROPEFFECT_NONE;
    return S_OK;
}

IFACEMETHODIMP DropTarget::DragLeave() {
    accepts_ = false;
    if (host_) host_->OnDropLeave();
    return S_OK;
}

IFACEMETHODIMP DropTarget::Drop(IDataObject* dataObject, DWORD, POINTL pt, DWORD* effect) {
    const bool accepted = accepts_;
    accepts_ = false;
    if (!host_) return S_OK;
    // Same target computation as the hover feedback: a point without a visible
    // receive target never accepts the drop.
    const bool target = accepted && host_->OnDropDragOver(POINT{pt.x, pt.y});
    if (effect) *effect = target ? DROPEFFECT_LINK : DROPEFFECT_NONE;
    host_->OnDropLeave();
    if (!target) return S_OK;
    std::vector<std::wstring> paths = ReadFileList(dataObject);
    if (!paths.empty()) host_->OnDropFiles(std::move(paths), POINT{pt.x, pt.y});
    return S_OK;
}

} // namespace tb
