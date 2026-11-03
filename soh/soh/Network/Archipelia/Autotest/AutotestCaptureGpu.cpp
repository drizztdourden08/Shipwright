// Archipelia autotest: the frame grab of the "capture" command (docs/archipelia/AUTOTEST.md, "Captures").
//
// How: QueueFrameGrab (called while ImGui builds the frame) adds a draw callback to the main viewport's foreground draw
// list. ImGui renders that list after every window, and LUS renders ImGui last (the game itself is an image in the
// "Main Game" window), so when the renderer backend runs the callback the bound render target holds the finished frame:
// game, menu and windows, as it is about to be presented. The callback copies that target to a staging texture and
// reads it back. This needs nothing from LUS: the DirectX 11 backend of ImGui (1.91+) publishes its device and context
// in GetPlatformIO().Renderer_RenderState during the callback. It works on a hidden desktop because it never reads the
// screen, only the swap chain's back buffer before Present.
#include "Autotest.h"

#include <cstdio>
#include <mutex>
#include <string>

#include <imgui.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d11.h>
#include <imgui_impl_dx11.h>
#endif

namespace Archipelia::Autotest {

namespace {

std::mutex sMutex;
bool sReady = false; // sGrab holds a finished grab
FrameGrab sGrab;

void Deliver(FrameGrab grab) {
    std::lock_guard<std::mutex> lock(sMutex);
    sGrab = std::move(grab);
    sReady = true;
}

#ifdef _WIN32
template <typename T> void Release(T*& object) {
    if (object != nullptr) {
        object->Release();
        object = nullptr;
    }
}

std::string Hr(const char* what, HRESULT hr) {
    char text[96];
    std::snprintf(text, sizeof(text), "%s failed (hr 0x%08lx)", what, static_cast<unsigned long>(hr));
    return text;
}

// Reads the render target bound right now into `grab` (RGB, top row first).
void ReadBoundTarget(ID3D11Device* device, ID3D11DeviceContext* context, FrameGrab* grab) {
    ID3D11RenderTargetView* view = nullptr;
    context->OMGetRenderTargets(1, &view, nullptr);
    if (view == nullptr) {
        grab->error = "no render target is bound";
        return;
    }
    ID3D11Resource* resource = nullptr;
    view->GetResource(&resource);
    Release(view);
    ID3D11Texture2D* target = nullptr;
    HRESULT hr = resource->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&target));
    Release(resource);
    if (FAILED(hr) || target == nullptr) {
        grab->error = Hr("the render target is not a 2D texture: QueryInterface", hr);
        return;
    }
    D3D11_TEXTURE2D_DESC desc{};
    target->GetDesc(&desc);

    bool bgr = false;
    switch (desc.Format) {
        case DXGI_FORMAT_R8G8B8A8_UNORM:
        case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        case DXGI_FORMAT_R8G8B8A8_TYPELESS:
            break;
        case DXGI_FORMAT_B8G8R8A8_UNORM:
        case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        case DXGI_FORMAT_B8G8R8A8_TYPELESS:
        case DXGI_FORMAT_B8G8R8X8_UNORM:
            bgr = true;
            break;
        default:
            Release(target);
            grab->error = "unsupported render target format " + std::to_string(static_cast<int>(desc.Format));
            return;
    }

    // A multisampled target is resolved into a plain texture first.
    ID3D11Texture2D* source = target;
    ID3D11Texture2D* resolved = nullptr;
    if (desc.SampleDesc.Count > 1) {
        D3D11_TEXTURE2D_DESC plain = desc;
        plain.SampleDesc.Count = 1;
        plain.SampleDesc.Quality = 0;
        plain.MipLevels = 1;
        plain.ArraySize = 1;
        plain.Usage = D3D11_USAGE_DEFAULT;
        plain.BindFlags = 0;
        plain.CPUAccessFlags = 0;
        plain.MiscFlags = 0;
        hr = device->CreateTexture2D(&plain, nullptr, &resolved);
        if (FAILED(hr)) {
            Release(target);
            grab->error = Hr("CreateTexture2D (resolve)", hr);
            return;
        }
        context->ResolveSubresource(resolved, 0, target, 0, desc.Format);
        source = resolved;
    }

    D3D11_TEXTURE2D_DESC stagingDesc = desc;
    stagingDesc.SampleDesc.Count = 1;
    stagingDesc.SampleDesc.Quality = 0;
    stagingDesc.MipLevels = 1;
    stagingDesc.ArraySize = 1;
    stagingDesc.Usage = D3D11_USAGE_STAGING;
    stagingDesc.BindFlags = 0;
    stagingDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    stagingDesc.MiscFlags = 0;
    ID3D11Texture2D* staging = nullptr;
    hr = device->CreateTexture2D(&stagingDesc, nullptr, &staging);
    if (FAILED(hr)) {
        Release(resolved);
        Release(target);
        grab->error = Hr("CreateTexture2D (staging)", hr);
        return;
    }
    context->CopySubresourceRegion(staging, 0, 0, 0, 0, source, 0, nullptr);
    Release(resolved);
    Release(target);

    D3D11_MAPPED_SUBRESOURCE mapped{};
    hr = context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped);
    if (FAILED(hr)) {
        Release(staging);
        grab->error = Hr("Map (staging)", hr);
        return;
    }
    grab->width = static_cast<int>(desc.Width);
    grab->height = static_cast<int>(desc.Height);
    grab->rgb.resize(static_cast<size_t>(desc.Width) * desc.Height * 3);
    for (UINT y = 0; y < desc.Height; y++) {
        const uint8_t* in = static_cast<const uint8_t*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch;
        uint8_t* out = grab->rgb.data() + static_cast<size_t>(y) * desc.Width * 3;
        for (UINT x = 0; x < desc.Width; x++, in += 4, out += 3) {
            out[0] = bgr ? in[2] : in[0];
            out[1] = in[1];
            out[2] = bgr ? in[0] : in[2];
        }
    }
    context->Unmap(staging, 0);
    Release(staging);
}
#endif

// Run by the ImGui renderer backend, inside its RenderDrawData, in draw order.
void OnGrab(const ImDrawList* /*list*/, const ImDrawCmd* /*cmd*/) {
    FrameGrab grab;
    const char* backend = ImGui::GetIO().BackendRendererName;
    const std::string name = backend == nullptr ? std::string() : std::string(backend);
#ifdef _WIN32
    if (name == "imgui_impl_dx11") {
        auto* state = static_cast<ImGui_ImplDX11_RenderState*>(ImGui::GetPlatformIO().Renderer_RenderState);
        if (state == nullptr || state->Device == nullptr || state->DeviceContext == nullptr) {
            grab.error = "the DirectX 11 render state is not available";
        } else {
            ReadBoundTarget(state->Device, state->DeviceContext, &grab);
        }
        Deliver(std::move(grab));
        return;
    }
#endif
    grab.error = "frame capture supports the DirectX 11 renderer only, this run uses \"" + name + "\"";
    Deliver(std::move(grab));
}

} // namespace

void QueueFrameGrab() {
    {
        std::lock_guard<std::mutex> lock(sMutex);
        sReady = false;
    }
    ImGui::GetForegroundDrawList(ImGui::GetMainViewport())->AddCallback(OnGrab, nullptr);
}

bool TakeFrameGrab(FrameGrab* grab) {
    std::lock_guard<std::mutex> lock(sMutex);
    if (!sReady) {
        return false;
    }
    *grab = std::move(sGrab);
    sGrab = FrameGrab();
    sReady = false;
    return true;
}

} // namespace Archipelia::Autotest
