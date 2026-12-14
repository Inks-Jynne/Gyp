#pragma once
#include <windows.h>
#include <oleidl.h>

#include <string>
#include <vector>

namespace tb {

class DropHost {
public:
    virtual ~DropHost() = default;
    // Called for DragEnter and every DragOver; screenPt is in screen pixels.
    // Returns true when the point is over a receive target.
    virtual bool OnDropDragOver(POINT screenPt) = 0;
    virtual void OnDropLeave() = 0;
    // Returns true when the drop was accepted by a target.
    virtual bool OnDropFiles(std::vector<std::wstring> paths, POINT screenPt) = 0;
};

// IDropTarget that accepts CF_HDROP from Explorer (7.5).
class DropTarget final : public IDropTarget {
public:
    explicit DropTarget(DropHost* host);
    ~DropTarget();

    // IUnknown
    IFACEMETHODIMP QueryInterface(REFIID riid, void** result) override;
    IFACEMETHODIMP_(ULONG) AddRef() override;
    IFACEMETHODIMP_(ULONG) Release() override;

    // IDropTarget
    IFACEMETHODIMP DragEnter(IDataObject* dataObject, DWORD keyState, POINTL pt, DWORD* effect) override;
    IFACEMETHODIMP DragOver(DWORD keyState, POINTL pt, DWORD* effect) override;
    IFACEMETHODIMP DragLeave() override;
    IFACEMETHODIMP Drop(IDataObject* dataObject, DWORD keyState, POINTL pt, DWORD* effect) override;

private:
    static std::vector<std::wstring> ReadFileList(IDataObject* dataObject);

    LONG refCount_ = 1;
    DropHost* host_ = nullptr;
    bool accepts_ = false;
};

} // namespace tb
