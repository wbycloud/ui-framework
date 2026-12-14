/* A real competing DirectComposition binding; no hooks in the runtime. */
#include <windows.h>
#include <dcomp.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;
static ComPtr<IDCompositionDevice> owner;
static ComPtr<IDCompositionTarget> occupied;

extern "C" int occupy_target(HWND child)
{
    if (!child) {
        occupied.Reset();
        owner.Reset();
        return 1;
    }
    return SUCCEEDED(DCompositionCreateDevice2(nullptr, IID_PPV_ARGS(&owner))) &&
           SUCCEEDED(owner->CreateTargetForHwnd(child, FALSE, &occupied));
}
