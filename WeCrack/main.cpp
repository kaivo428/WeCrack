#include "menu.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_dx11.h"
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <wrl/client.h>
#include <d3d11.h>
#include <wincodec.h>
#include <algorithm>
#include <stdexcept>
#include <cmath>
#include <vector>

using Microsoft::WRL::ComPtr;
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace {
float scale = 1;
LRESULT CALLBACK windowProc(HWND window, UINT msg, WPARAM wp, LPARAM lp) {
    if (ImGui_ImplWin32_WndProcHandler(window, msg, wp, lp))
        return 1;
    if (msg == WM_NCHITTEST) {
        POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ScreenToClient(window, &p);
        if (p.y < 64 * scale && p.x < 932 * scale &&
            (!ImGui::GetCurrentContext() || !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)))
            return HTCAPTION;
    }
    if (msg == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }
    if (msg == WM_SYSCOMMAND && (wp & 0xfff0) == SC_KEYMENU)
        return 0;
    return DefWindowProc(window, msg, wp, lp);
}

void check(HRESULT hr) {
    if (FAILED(hr))
        throw std::runtime_error("Could not initialize graphics or process an image.");
}
struct Resource {
    BYTE* bytes;
    DWORD size;
    explicit Resource(int id) {
        auto r = FindResource(nullptr, MAKEINTRESOURCE(id), RT_RCDATA);
        size = SizeofResource(nullptr, r);
        bytes = static_cast<BYTE*>(LockResource(LoadResource(nullptr, r)));
        if (!bytes)
            throw std::runtime_error("Missing embedded asset.");
    }
};
ImFont* font(int id, float px) {
    Resource r(id);
    ImFontConfig cfg;
    cfg.FontDataOwnedByAtlas = false;
    cfg.OversampleH = 3;
    cfg.OversampleV = 2;
    static const ImWchar ranges[] = {32, 255, 0x2026, 0x2026, 0};
    return ImGui::GetIO().Fonts->AddFontFromMemoryTTF(r.bytes, r.size, px * scale, &cfg, ranges);
}

ComPtr<ID3D11ShaderResourceView> loadTexture(IWICImagingFactory* wic, ID3D11Device* device, int id, float w,
                                             float h) {
    Resource r(id);
    ComPtr<IWICStream> stream;
    check(wic->CreateStream(&stream));
    check(stream->InitializeFromMemory(r.bytes, r.size));
    ComPtr<IWICBitmapDecoder> decoder;
    check(wic->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, &decoder));
    ComPtr<IWICBitmapFrameDecode> frame;
    check(decoder->GetFrame(0, &frame));
    const UINT width = UINT(std::round(w * scale)), height = UINT(std::round(h * scale));
    ComPtr<IWICBitmapScaler> scaler;
    check(wic->CreateBitmapScaler(&scaler));
    check(scaler->Initialize(frame.Get(), width, height, WICBitmapInterpolationModeFant));
    ComPtr<IWICFormatConverter> converter;
    check(wic->CreateFormatConverter(&converter));
    check(converter->Initialize(scaler.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr,
                                0, WICBitmapPaletteTypeCustom));
    std::vector<BYTE> pixels(width * height * 4);
    check(converter->CopyPixels(nullptr, width * 4, UINT(pixels.size()), pixels.data()));
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = width;
    desc.Height = height;
    desc.ArraySize = desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    desc.MipLevels = 1;
    D3D11_SUBRESOURCE_DATA data{pixels.data(), width * 4, 0};
    ComPtr<ID3D11Texture2D> texture;
    check(device->CreateTexture2D(&desc, &data, &texture));
    ComPtr<ID3D11ShaderResourceView> view;
    check(device->CreateShaderResourceView(texture.Get(), nullptr, &view));
    return view;
}

void run(HINSTANCE instance) {
    ImGui_ImplWin32_EnableDpiAwareness();
    WNDCLASSEX wc{};
    wc.cbSize = sizeof(wc);
    wc.hInstance = instance;
    wc.lpfnWndProc = windowProc;
    wc.style = CS_DROPSHADOW;
    wc.lpszClassName = L"WeCrack";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    auto loadIcon = [&](int cx, int cy) {
        return static_cast<HICON>(LoadImage(instance, MAKEINTRESOURCE(1), IMAGE_ICON, GetSystemMetrics(cx),
                                            GetSystemMetrics(cy), 0));
    };
    wc.hIcon = loadIcon(SM_CXICON, SM_CYICON);
    wc.hIconSm = loadIcon(SM_CXSMICON, SM_CYSMICON);
    if (!wc.hIcon || !wc.hIconSm || !RegisterClassEx(&wc))
        throw std::runtime_error("Could not register the WeCrack window and icons.");
    RECT work{};
    SystemParametersInfo(SPI_GETWORKAREA, 0, &work, 0);
    scale = ImGui_ImplWin32_GetDpiScaleForMonitor(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY));
    scale = std::min({scale, (work.right - work.left - 16.f) / ui::width,
                      (work.bottom - work.top - 16.f) / ui::height});
    int w = int(std::round(ui::width * scale)), h = int(std::round(ui::height * scale));
    HWND window = CreateWindow(wc.lpszClassName, L"WeCrack", WS_POPUP | WS_MINIMIZEBOX | WS_SYSMENU,
                               (work.left + work.right - w) / 2, (work.top + work.bottom - h) / 2, w, h,
                               nullptr, nullptr, instance, nullptr);
    if (!window)
        throw std::runtime_error("Could not create window.");
    int rounded = 2;
    DwmSetWindowAttribute(window, 33, &rounded, sizeof(rounded));

    DXGI_SWAP_CHAIN_DESC swap{};
    swap.BufferDesc.Width = w;
    swap.BufferDesc.Height = h;
    swap.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    swap.BufferCount = 2;
    swap.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    swap.OutputWindow = window;
    swap.SampleDesc.Count = 1;
    swap.Windowed = TRUE;
    ComPtr<IDXGISwapChain> chain;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> ctx;
    auto create = [&](D3D_DRIVER_TYPE type) {
        return D3D11CreateDeviceAndSwapChain(nullptr, type, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &swap,
                                             &chain, &device, nullptr, &ctx);
    };
    if (FAILED(create(D3D_DRIVER_TYPE_HARDWARE)))
        check(create(D3D_DRIVER_TYPE_WARP));
    ComPtr<ID3D11Texture2D> back;
    check(chain->GetBuffer(0, IID_PPV_ARGS(&back)));
    ComPtr<ID3D11RenderTargetView> target;
    check(device->CreateRenderTargetView(back.Get(), nullptr, &target));
    ComPtr<IWICImagingFactory> wic;
    check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)));
    ComPtr<ID3D11ShaderResourceView> banner, smallLogo;
    auto folds = loadTexture(wic.Get(), device.Get(), 107, 224, 224);
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    ui::Assets assets{scale,
                      0,
                      (ImTextureID)folds.Get(),
                      0,
                      font(102, 17.5f),
                      font(102, 15.5f),
                      font(103, 17.5f),
                      font(103, 19.5f),
                      font(104, 25),
                      font(104, 44),
                      font(105, 18.5f),
                      font(105, 16.5f)};
    ImGui::StyleColorsDark();
    auto& style = ImGui::GetStyle();
    style.Colors[ImGuiCol_PopupBg] = {.105f, .122f, .15f, 1};
    style.Colors[ImGuiCol_Border] = {.20f, .22f, .26f, 1};
    style.Colors[ImGuiCol_NavCursor] = {.25f, .9f, .72f, 1};
    style.WindowPadding = {10, 7};
    style.PopupRounding = 8;
    style.ScaleAllSizes(scale);
    ImGui_ImplWin32_Init(window);
    ImGui_ImplDX11_Init(device.Get(), ctx.Get());
    ShowWindow(window, SW_SHOW);
    ui::Session state;
    state.start(ui::Job::Startup);

    bool done = false;
    while (!done) {
        MSG msg;
        while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
            if (msg.message == WM_QUIT)
                done = true;
        }
        if (done)
            break;
        if (IsIconic(window)) {
            WaitMessage();
            continue;
        }
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        // A long frame (for example after restoring the window) must not jump the whole startup.
        const bool loading = state.job == ui::Job::Startup || state.job == ui::Job::Discover;
        state.tick(loading ? std::min(io.DeltaTime, .1f) : io.DeltaTime);
        if (state.job != ui::Job::Startup && !banner) {
            banner = loadTexture(wic.Get(), device.Get(), 101, 650, 218);
            smallLogo = loadTexture(wic.Get(), device.Get(), 106, 38, 38);
            assets.banner = (ImTextureID)banner.Get();
            assets.smallLogo = (ImTextureID)smallLogo.Get();
        }
        auto action = ui::draw(assets, state);
        if (action == ui::Action::Minimize)
            ShowWindow(window, SW_MINIMIZE);
        if (action == ui::Action::Close)
            done = true;
        ImGui::Render();
        ctx->OMSetRenderTargets(1, target.GetAddressOf(), nullptr);
        const float clear[] = {0.05f, 0.05f, 0.06f, 1};
        ctx->ClearRenderTargetView(target.Get(), clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        check(chain->Present(1, 0));
    }
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    DestroyWindow(window);
    UnregisterClass(wc.lpszClassName, instance);
    DestroyIcon(wc.hIconSm);
    DestroyIcon(wc.hIcon);
}
} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, LPWSTR, int) {
    try {
        check(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
        run(instance);
        CoUninitialize();
        return 0;
    } catch (const std::exception& e) {
        MessageBoxA(nullptr, e.what(), "WeCrack", MB_ICONERROR);
        return 1;
    }
}
