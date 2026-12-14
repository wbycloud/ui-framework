/* Private Windows SDK bridge. App-facing code and Light layout remain C11. */
#include "light_dx.h"
#include <d3d11.h>
#include <dcomp.h>
#include <wrl/client.h>
#include <new>

using Microsoft::WRL::ComPtr;

namespace {
struct Hardware {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDCompositionDevice> compositor;
    unsigned views = 0;
};

/* Multiple component HWNDs on a UI thread share the D3D device. Do not keep
 * a COM reference in TLS after the last window or across a DLL unload. */
thread_local Hardware *hardware;

HRESULT acquire(Hardware **result)
{
    if (!hardware) {
        Hardware *h = new(std::nothrow) Hardware;
        if (!h) return E_OUTOFMEMORY;
        HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION,
            &h->device, nullptr, &h->context);
        ComPtr<IDXGIDevice> device;
        if (SUCCEEDED(hr)) hr = h->device.As(&device);
        if (SUCCEEDED(hr)) hr = DCompositionCreateDevice(device.Get(), IID_PPV_ARGS(&h->compositor));
        if (FAILED(hr)) { delete h; return hr; }
        hardware = h;
    }
    hardware->views++;
    *result = hardware;
    return S_OK;
}

#define DX_TRY(call) do { HRESULT result_ = (call); if (FAILED(result_)) return result_; } while (0)

/* A successful BeginDraw owns exactly one EndDraw, even when QI fails. The
 * returned texture can be an atlas, not the application's client surface. */
HRESULT upload(Hardware *h, IDCompositionSurface *surface, const RECT &area, const void *data)
{
    ComPtr<IDXGISurface> buffer;
    ComPtr<ID3D11Texture2D> texture;
    POINT origin = {};
    DX_TRY(surface->BeginDraw(&area, IID_PPV_ARGS(&buffer), &origin));
    HRESULT hr = buffer.As(&texture);
    if (SUCCEEDED(hr)) {
        UINT x = static_cast<UINT>(origin.x), y = static_cast<UINT>(origin.y);
        UINT w = area.right - area.left, height = area.bottom - area.top;
        D3D11_BOX dest = {x, y, 0, x + w, y + height, 1};
        h->context->UpdateSubresource(texture.Get(), 0, &dest, data, w * 4, 0);
    }
    texture.Reset();
    buffer.Reset();
    HRESULT end = surface->EndDraw();
    return FAILED(hr) ? hr : end;
}
}

struct lw_dx {
    Hardware *gpu = nullptr;
    HWND window = nullptr;
    ComPtr<IDCompositionTarget> target;
    bool active = false;
};

HRESULT lw_dx_create(HWND window, lw_dx_t **out)
{
    lw_dx *dx = new(std::nothrow) lw_dx;
    if (!dx) return E_OUTOFMEMORY;
    HRESULT hr = acquire(&dx->gpu);
    if (FAILED(hr)) { delete dx; return hr; }
    dx->window = window;
    *out = dx;
    return S_OK;
}

void lw_dx_destroy(lw_dx_t *dx)
{
    if (!dx) return;
    if (dx->target) {
        dx->target->SetRoot(nullptr);
        dx->gpu->compositor->Commit();
    }
    Hardware *gpu = dx->gpu;
    delete dx;
    if (gpu && !--gpu->views) {
        hardware = nullptr;
        delete gpu;
    }
}

HRESULT lw_dx_fade(lw_dx_t *dx, RECT area, const void *start, unsigned ms)
{
    auto *compositor = dx->gpu->compositor.Get();
    if (!ms) {
        if (!dx->active) return S_OK;
        DX_TRY(dx->target->SetRoot(nullptr));
        dx->active = false;
        return compositor->Commit();
    }
    DX_TRY(dx->gpu->device->GetDeviceRemovedReason());
    if (!dx->target)
        DX_TRY(compositor->CreateTargetForHwnd(dx->window, FALSE, &dx->target));
    ComPtr<IDCompositionVisual> overlay;
    ComPtr<IDCompositionSurface> layer;
    ComPtr<IDCompositionEffectGroup> opacity;
    ComPtr<IDCompositionAnimation> curve;
    RECT local = {0, 0, area.right - area.left, area.bottom - area.top};
    DX_TRY(compositor->CreateSurface(local.right, local.bottom,
        DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_ALPHA_MODE_IGNORE, &layer));
    DX_TRY(upload(dx->gpu, layer.Get(), local, start));
    DX_TRY(compositor->CreateVisual(&overlay));
    DX_TRY(overlay->SetContent(layer.Get()));
    DX_TRY(overlay->SetOffsetX(static_cast<float>(area.left)));
    DX_TRY(overlay->SetOffsetY(static_cast<float>(area.top)));
    DX_TRY(compositor->CreateEffectGroup(&opacity));
    DX_TRY(compositor->CreateAnimation(&curve));
    /* Light's remaining contribution from the old color is (1-t)^2. */
    const float rate = 1000.f / ms;
    DX_TRY(curve->AddCubic(0, 1.f, -2.f * rate, rate * rate, 0.f));
    DX_TRY(curve->End(ms / 1000., 0.f));
    DX_TRY(opacity->SetOpacity(curve.Get()));
    DX_TRY(overlay->SetEffect(opacity.Get()));
    DX_TRY(dx->target->SetRoot(overlay.Get()));
    DX_TRY(dx->gpu->device->GetDeviceRemovedReason());
    dx->active = true;
    return compositor->Commit();
}
