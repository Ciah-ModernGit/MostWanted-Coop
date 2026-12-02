#include "render/SplitScreenRenderer.h"
#include "core/ConfigurationManager.h"
#include "core/CrashDiagnostics.h"
#include "core/HookManager.h"
#include "core/Logger.h"
#include "game/GameAddresses.h"
#include "game/GameTypes.h"
#include "garage/SplitCarSelect.h"
#include "garage/SplitCustomizeShop.h"
#include "input/InputRouter.h"
#include "player/PlayerContext.h"
#include "render/CameraManager.h"
#include "ui/NativeUIManager.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shlobj.h>
#include <d3d9.h>
#include <cstdio>
#include <cstring>

namespace Coop::Render {

namespace {
    // ------------------------------------------------------------------------
    // FrameMalloc Expansion (400 KB -> 2 x 4 MB)
    // ------------------------------------------------------------------------
    constexpr uint32_t kExpandedFrameMallocSize = 0x400000; // 4 MB per buffer
    uint8_t* g_frameBuffers[2]  = { nullptr, nullptr };
    int      g_frameBufToggle   = 1;
    uint32_t g_peakLoggedBytes  = 0;

    void Hook_SwapFrameMalloc() {
        uint8_t*& bufCur   = Game::MemAt<uint8_t*>(0x00915128);
        uint8_t*& bufOther = Game::MemAt<uint8_t*>(0x0091512C);
        uint8_t*& pos      = Game::MemAt<uint8_t*>(0x00915F84);
        uint32_t& failed   = Game::MemAt<uint32_t>(0x00915F94);
        uint32_t& failAmt  = Game::MemAt<uint32_t>(0x00915F98);
        uint32_t& maxFail  = Game::MemAt<uint32_t>(0x00915F9C);
        int&      largest  = Game::MemAt<int>(0x00915FA0);

        if (failed && failAmt > maxFail) maxFail = failAmt;
        int used = static_cast<int>(pos - bufCur);
        failed = 0;
        failAmt = 0;
        if (used > largest) largest = used;

        Game::MemAt<int>(0x00915FA4) = used;
        Game::MemAt<int>(0x00915124) = Game::MemAt<int>(0x00915120);
        Game::MemAt<int>(0x00915120) = used;

        g_frameBufToggle ^= 1;
        uint8_t* next = g_frameBuffers[g_frameBufToggle];
        bufOther = bufCur;
        bufCur   = next;

        Game::MemAt<uint8_t*>(0x00915F80) = next;
        pos = next;
        Game::MemAt<uint8_t*>(0x00915F88) = next + kExpandedFrameMallocSize;
        Game::MemAt<uint32_t>(0x00915F7C) = kExpandedFrameMallocSize;
        Game::MemAt<uint32_t>(0x00915F90) = 0;

        if (static_cast<uint32_t>(largest) >= g_peakLoggedBytes + 0x80000u) {
            g_peakLoggedBytes = static_cast<uint32_t>(largest) & ~0x7FFFFu;
            Core::Logger::Diag("FrameMalloc peak usage: %u KB / %u KB", static_cast<unsigned>(largest) / 1024u, kExpandedFrameMallocSize / 1024u);
        }
    }

    void InstallExpandedFrameMemory() {
        for (int i = 0; i < 2; ++i) {
            g_frameBuffers[i] = static_cast<uint8_t*>(VirtualAlloc(nullptr, kExpandedFrameMallocSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        }
        if (!g_frameBuffers[0] || !g_frameBuffers[1]) {
            Core::Logger::Warn("FrameMalloc VirtualAlloc failed; keeping vanilla 400 KB buffer.");
            return;
        }
        if (!Core::HookManager::HookCall("SwapFrameMalloc", Addr::kCallSwapFrameMalloc, reinterpret_cast<void*>(&Hook_SwapFrameMalloc), Addr::kFnSwapFrameMalloc)) {
            return;
        }
        // Guard RenderTextureHeadlights @ 0x007381A0 against null-pointer write if FrameMalloc ever fails
        const auto* hl = reinterpret_cast<const uint8_t*>(Addr::kRenderTexHeadlights);
        if (hl[0] == 0xA1 && *reinterpret_cast<const uint32_t*>(hl + 1) == 0x00915F98u) {
            uint8_t jmp[5] = { 0xE9, 0, 0, 0, 0 };
            int32_t rel = static_cast<int32_t>(0x007382F5 - (Addr::kRenderTexHeadlights + 5));
            std::memcpy(jmp + 1, &rel, 4);
            Core::HookManager::PatchBytes("RenderTextureHeadlightsGuard", Addr::kRenderTexHeadlights, jmp, hl, 5);
        }
        Core::Logger::Info("FrameMalloc expanded to 2 x %u KB.", kExpandedFrameMallocSize / 1024u);
    }

    // ------------------------------------------------------------------------
    // D3D9 Two-Pass Capture & Top/Bottom Composition
    // ------------------------------------------------------------------------
    IDirect3DDevice9* GetD3DDevice() {
        return Game::MemAt<IDirect3DDevice9*>(Addr::kD3DDevicePtr);
    }

    IDirect3DTexture9*    g_captureTex[2]    = { nullptr, nullptr };
    bool                  g_captured[2]      = { false, false };
    UINT                  g_rtWidth          = 0;
    UINT                  g_rtHeight         = 0;
    D3DFORMAT             g_rtFormat         = D3DFMT_UNKNOWN;
    IDirect3DStateBlock9* g_composeState     = nullptr;
    IDirect3DDevice9*     g_hookedDevice     = nullptr;

    using D3DResetFn        = HRESULT(STDMETHODCALLTYPE*)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);
    using CompositeSkin32Fn = int(__cdecl*)(void*);
    D3DResetFn            g_origD3DReset           = nullptr;
    CompositeSkin32Fn     g_origCompositeCarSkin32 = nullptr;

    struct SwatchTableEntry {
        uint32_t totalPixels    = 0;
        int32_t  counts[4]{};
        uint32_t indices[4][16]{};
        bool     valid          = false;
    };

    constexpr size_t      kMaxSwatchCache = 8;
    SwatchTableEntry      g_swatchCache[kMaxSwatchCache]{};
    size_t                g_swatchCacheCount = 0;

    int __cdecl Hook_CompositeCarSkin32(void* params) {
        if (!g_origCompositeCarSkin32) return 0;

        uint8_t* tex = params ? *reinterpret_cast<uint8_t**>(params) : nullptr;
        if (!tex || tex[0x4A] != 0x20u) {
            return g_origCompositeCarSkin32(params);
        }

        const int16_t w = *reinterpret_cast<const int16_t*>(tex + 0x44);
        const int16_t h = *reinterpret_cast<const int16_t*>(tex + 0x46);
        if (w <= 0 || h <= 0) {
            return 0;
        }

        const uint32_t totalPixels = static_cast<uint32_t>(w) * static_cast<uint32_t>(h);
        auto* cachedFlag   = reinterpret_cast<int32_t*>(Addr::kSkinSwatchCachedFlag);
        auto* globalCounts = reinterpret_cast<int32_t*>(Addr::kSkinSwatchCounts);
        auto* globalIdx    = reinterpret_cast<uint32_t*>(Addr::kSkinSwatchIndices);

        for (size_t i = 0; i < g_swatchCacheCount; ++i) {
            if (g_swatchCache[i].valid && g_swatchCache[i].totalPixels == totalPixels) {
                std::memcpy(globalCounts, g_swatchCache[i].counts, sizeof(g_swatchCache[i].counts));
                std::memcpy(globalIdx, g_swatchCache[i].indices, sizeof(g_swatchCache[i].indices));
                *cachedFlag = 1;
                return g_origCompositeCarSkin32(params);
            }
        }

        // First time seeing this skin resolution: force vanilla rescan with clean tables
        *cachedFlag = 0;
        std::memset(globalCounts, 0, sizeof(int32_t) * 4);
        std::memset(globalIdx, 0, sizeof(uint32_t) * 4 * 16);

        const int res = g_origCompositeCarSkin32(params);

        SwatchTableEntry entry{};
        entry.totalPixels = totalPixels;
        entry.valid       = true;
        std::memcpy(entry.counts, globalCounts, sizeof(entry.counts));
        std::memcpy(entry.indices, globalIdx, sizeof(entry.indices));
        SplitScreenRenderer::SanitizeSkinSwatchTable(totalPixels, entry.counts, entry.indices);
        std::memcpy(globalCounts, entry.counts, sizeof(entry.counts));
        std::memcpy(globalIdx, entry.indices, sizeof(entry.indices));

        if (g_swatchCacheCount >= kMaxSwatchCache) {
            for (size_t i = 1; i < kMaxSwatchCache; ++i) {
                g_swatchCache[i - 1] = g_swatchCache[i];
            }
            g_swatchCacheCount = kMaxSwatchCache - 1;
        }
        g_swatchCache[g_swatchCacheCount++] = entry;

        Core::Logger::Diag(
            "CompositeCarSkin32Bit: cached sanitized swatch table for %dx%d (%u px).",
            static_cast<int>(w), static_cast<int>(h), static_cast<unsigned>(totalPixels));
        return res;
    }

    int                   g_frameCounter     = 0;
    int                   g_currentPass      = 0; // 0 = normal, 1 = P1 upper pass, 2 = P2 lower pass
    bool                  g_splitWasActive   = false;
    int                   g_savedMotionBlur  = -1;

    uintptr_t             g_origDisplayInner = Addr::kFnDisplayFrameInner;
    uintptr_t             g_origFERender     = Addr::kFnFEManagerRender;
    uintptr_t             g_origQRAddOpt     = Addr::kFnIconScrollerAddOpt;
    uintptr_t             g_origCreateMPProf = Addr::kFnCreateMPProfile;

    constexpr size_t kMaxOverlayCallbacks = 8;
    SplitScreenRenderer::OverlayRenderCallback g_overlayCallbacks[kMaxOverlayCallbacks] = {};
    size_t g_overlayCallbackCount = 0;

    SplitScreenRenderer::DeviceResetCallback g_resetCallbacks[kMaxOverlayCallbacks] = {};
    size_t g_resetCallbackCount = 0;

    void ReleaseD3DDefaultResources() {
        for (size_t i = 0; i < g_resetCallbackCount; ++i) {
            if (g_resetCallbacks[i]) {
                g_resetCallbacks[i]();
            }
        }
        for (auto*& tex : g_captureTex) {
            if (tex) {
                tex->Release();
                tex = nullptr;
            }
        }
        if (g_composeState) {
            g_composeState->Release();
            g_composeState = nullptr;
        }
        g_rtWidth = g_rtHeight = 0;
    }

    HRESULT STDMETHODCALLTYPE Hook_D3DDeviceReset(IDirect3DDevice9* dev, D3DPRESENT_PARAMETERS* pp) {
        Core::Logger::Info("IDirect3DDevice9::Reset detected — releasing D3DPOOL_DEFAULT split-screen surfaces.");
        ReleaseD3DDefaultResources();
        if (pp && Core::ConfigurationManager::Get().borderlessWindowed) {
            pp->Windowed = TRUE;
            pp->FullScreen_RefreshRateInHz = 0;
        }
        return g_origD3DReset(dev, pp);
    }

    void EnsureBorderlessFullscreenWindow() {
        if (!Core::ConfigurationManager::Get().borderlessWindowed) return;
        if (Game::MemAt<int>(0x00982BF0) == 0) return;

        HWND hwnd = Game::MemAt<HWND>(0x00982BF4);
        if (!hwnd || !IsWindow(hwnd)) return;

        HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (!GetMonitorInfoA(mon, &mi)) return;

        const int monX = mi.rcMonitor.left;
        const int monY = mi.rcMonitor.top;
        const int monW = mi.rcMonitor.right - mi.rcMonitor.left;
        const int monH = mi.rcMonitor.bottom - mi.rcMonitor.top;

        LONG style = GetWindowLongA(hwnd, GWL_STYLE);
        RECT winRc{};
        GetWindowRect(hwnd, &winRc);
        const bool hasBorders = (style & (WS_CAPTION | WS_THICKFRAME | WS_BORDER | WS_DLGFRAME)) != 0;
        const bool sizeMismatch = (winRc.left != monX) || (winRc.top != monY) ||
                                  ((winRc.right - winRc.left) != monW) || ((winRc.bottom - winRc.top) != monH);
        if (hasBorders || sizeMismatch) {
            LONG newStyle = (style & ~(WS_CAPTION | WS_THICKFRAME | WS_BORDER | WS_DLGFRAME | WS_SYSMENU)) | WS_POPUP | WS_VISIBLE;
            SetWindowLongA(hwnd, GWL_STYLE, newStyle);
            // HWND_NOTOPMOST ensures Windows Snipping Tool (Win+Shift+S), Xbox Game Bar & Alt+Tab overlay cleanly!
            SetWindowPos(hwnd, HWND_NOTOPMOST, monX, monY, monW, monH, SWP_FRAMECHANGED | SWP_NOACTIVATE | SWP_SHOWWINDOW);
            Core::Logger::Info("Applied Borderless Fullscreen Window (%dx%d at %d,%d) — screenshots & Alt+Tab active.", monW, monH, monX, monY);
        }
    }

    uint8_t* g_tachGuardStub = nullptr;

    // Defensive null-guard on Hud_Tachometer @ 0x0059EB03 (`mov ecx, [eax+0x2C]; mov edx, [ecx+0x38]`)
    void InstallTachometerNullGuard() {
        const uint8_t exp[6] = { 0x8B, 0x48, 0x2C, 0x8B, 0x51, 0x38 };
        const auto* site = reinterpret_cast<const uint8_t*>(0x0059EB03);
        if (std::memcmp(site, exp, sizeof(exp)) != 0) return;

        g_tachGuardStub = static_cast<uint8_t*>(VirtualAlloc(nullptr, 48, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        if (!g_tachGuardStub) return;

        int k = 0;
        // xor edx, edx; test eax, eax; jz skip; mov ecx, [eax+0x2C]; test ecx, ecx; jz skip; mov edx, [ecx+0x38]; skip: jmp 0x0059EB09
        g_tachGuardStub[k++] = 0x33; g_tachGuardStub[k++] = 0xD2;             // xor edx, edx
        g_tachGuardStub[k++] = 0x85; g_tachGuardStub[k++] = 0xC0;             // test eax, eax
        g_tachGuardStub[k++] = 0x74; g_tachGuardStub[k++] = 0x0A;             // jz +10
        g_tachGuardStub[k++] = 0x8B; g_tachGuardStub[k++] = 0x48; g_tachGuardStub[k++] = 0x2C; // mov ecx, [eax+0x2C]
        g_tachGuardStub[k++] = 0x85; g_tachGuardStub[k++] = 0xC9;             // test ecx, ecx
        g_tachGuardStub[k++] = 0x74; g_tachGuardStub[k++] = 0x03;             // jz +3
        g_tachGuardStub[k++] = 0x8B; g_tachGuardStub[k++] = 0x51; g_tachGuardStub[k++] = 0x38; // mov edx, [ecx+0x38]
        g_tachGuardStub[k++] = 0xE9;
        int32_t relBack = static_cast<int32_t>(0x0059EB09 - (reinterpret_cast<uintptr_t>(g_tachGuardStub) + k + 4));
        std::memcpy(g_tachGuardStub + k, &relBack, 4); k += 4;

        uint8_t jmp[6] = { 0xE9, 0, 0, 0, 0, 0x90 };
        int32_t relStub = static_cast<int32_t>(reinterpret_cast<uintptr_t>(g_tachGuardStub) - (0x0059EB03 + 5));
        std::memcpy(jmp + 1, &relStub, 4);
        Core::HookManager::PatchBytes("HudTachometerNullGuard", 0x0059EB03, jmp, exp, 6);
    }

    bool g_prevScreenshotKey = false;

    void SaveD3DBackbufferScreenshot() {
        IDirect3DDevice9* dev = GetD3DDevice();
        if (!dev) return;

        IDirect3DSurface9* rt = nullptr;
        if (FAILED(dev->GetRenderTarget(0, &rt)) || !rt) return;

        D3DSURFACE_DESC desc{};
        rt->GetDesc(&desc);
        if (desc.Width == 0 || desc.Height == 0 ||
            (desc.Format != D3DFMT_X8R8G8B8 && desc.Format != D3DFMT_A8R8G8B8)) {
            rt->Release();
            return;
        }

        IDirect3DSurface9* sysSurf = nullptr;
        if (FAILED(dev->CreateOffscreenPlainSurface(desc.Width, desc.Height, desc.Format, D3DPOOL_SYSTEMMEM, &sysSurf, nullptr)) || !sysSurf) {
            rt->Release();
            return;
        }

        HRESULT hr = dev->GetRenderTargetData(rt, sysSurf);
        rt->Release();
        if (FAILED(hr)) {
            sysSurf->Release();
            return;
        }

        D3DLOCKED_RECT lr{};
        if (FAILED(sysSurf->LockRect(&lr, nullptr, D3DLOCK_READONLY)) || !lr.pBits) {
            sysSurf->Release();
            return;
        }

        const uint32_t w = desc.Width;
        const uint32_t h = desc.Height;
        const uint32_t rowStride24 = ((w * 3u + 3u) & ~3u);
        const uint32_t imgBytes24  = rowStride24 * h;

        // 1. Copy to Windows Clipboard (CF_DIB) so Ctrl+V works anywhere immediately!
        HGLOBAL hDib = GlobalAlloc(GMEM_MOVEABLE, sizeof(BITMAPINFOHEADER) + imgBytes24);
        if (hDib) {
            auto* dib = static_cast<uint8_t*>(GlobalLock(hDib));
            if (dib) {
                auto* bih = reinterpret_cast<BITMAPINFOHEADER*>(dib);
                std::memset(bih, 0, sizeof(*bih));
                bih->biSize        = sizeof(BITMAPINFOHEADER);
                bih->biWidth       = static_cast<LONG>(w);
                bih->biHeight      = static_cast<LONG>(h); // bottom-up DIB
                bih->biPlanes      = 1;
                bih->biBitCount    = 24;
                bih->biCompression = BI_RGB;
                bih->biSizeImage   = imgBytes24;

                uint8_t* dstPixels = dib + sizeof(BITMAPINFOHEADER);
                for (uint32_t y = 0; y < h; ++y) {
                    const auto* srcRow = reinterpret_cast<const uint8_t*>(lr.pBits) + (h - 1u - y) * lr.Pitch;
                    uint8_t* dstRow    = dstPixels + y * rowStride24;
                    for (uint32_t x = 0; x < w; ++x) {
                        dstRow[x * 3 + 0] = srcRow[x * 4 + 0]; // B
                        dstRow[x * 3 + 1] = srcRow[x * 4 + 1]; // G
                        dstRow[x * 3 + 2] = srcRow[x * 4 + 2]; // R
                    }
                }
                GlobalUnlock(hDib);

                // Also write to Documents\NFS Most Wanted\Screenshots\NFSMW_Coop_*.bmp
                char docsDir[MAX_PATH] = {};
                if (SUCCEEDED(SHGetFolderPathA(nullptr, CSIDL_PERSONAL, nullptr, SHGFP_TYPE_CURRENT, docsDir))) {
                    char nfsDir[MAX_PATH] = {}, shotDir[MAX_PATH] = {}, filePath[MAX_PATH] = {};
                    std::snprintf(nfsDir, sizeof(nfsDir), "%s\\NFS Most Wanted", docsDir);
                    std::snprintf(shotDir, sizeof(shotDir), "%s\\Screenshots", nfsDir);
                    CreateDirectoryA(nfsDir, nullptr);
                    CreateDirectoryA(shotDir, nullptr);

                    SYSTEMTIME st{};
                    GetLocalTime(&st);
                    std::snprintf(
                        filePath, sizeof(filePath),
                        "%s\\NFSMW_Coop_%04u%02u%02u_%02u%02u%02u_%03u.bmp",
                        shotDir, st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);

                    FILE* f = nullptr;
                    fopen_s(&f, filePath, "wb");
                    if (f) {
                        const void* locked = GlobalLock(hDib);
                        if (locked) {
                            BITMAPFILEHEADER bfh{};
                            bfh.bfType    = 0x4D42; // 'BM'
                            bfh.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
                            bfh.bfSize    = bfh.bfOffBits + imgBytes24;
                            std::fwrite(&bfh, 1, sizeof(bfh), f);
                            std::fwrite(locked, 1, sizeof(BITMAPINFOHEADER) + imgBytes24, f);
                            GlobalUnlock(hDib);
                        }
                        std::fclose(f);
                        Core::Logger::Info("Saved screenshot: %s", filePath);
                    }
                }

                HWND hwnd = Game::MemAt<HWND>(0x00982BF4);
                if (OpenClipboard(hwnd)) {
                    EmptyClipboard();
                    if (!SetClipboardData(CF_DIB, hDib)) {
                        GlobalFree(hDib);
                    }
                    CloseClipboard();
                } else {
                    GlobalFree(hDib);
                }
                UI::NativeUIManager::ShowBannerNotice("SCREENSHOT CAPTURED (CLIPBOARD + DOCUMENTS\\NFS MOST WANTED\\SCREENSHOTS)", 3000);
            } else {
                GlobalFree(hDib);
            }
        }

        sysSurf->UnlockRect();
        sysSurf->Release();
    }

    void PollScreenshotHotkey() {
        HWND fg = GetForegroundWindow();
        DWORD pid = 0;
        if (fg) GetWindowThreadProcessId(fg, &pid);
        if (pid != GetCurrentProcessId()) {
            g_prevScreenshotKey = false;
            return;
        }
        int shotVk = Core::ConfigurationManager::Get().screenshotKey;
        bool down = ((shotVk > 0 && (GetAsyncKeyState(shotVk) & 0x8000) != 0) ||
                     (GetAsyncKeyState(VK_SNAPSHOT) & 0x8000) != 0);
        if (down && !g_prevScreenshotKey) {
            SaveD3DBackbufferScreenshot();
        }
        g_prevScreenshotKey = down;
    }

    void EnsureDeviceResetHooked() {
        IDirect3DDevice9* dev = GetD3DDevice();
        if (!dev || dev == g_hookedDevice) return;
        void** vtbl = *reinterpret_cast<void***>(dev);
        if (vtbl[16] != reinterpret_cast<void*>(&Hook_D3DDeviceReset)) {
            g_origD3DReset = reinterpret_cast<D3DResetFn>(vtbl[16]);
            void* detour = reinterpret_cast<void*>(&Hook_D3DDeviceReset);
            Core::HookManager::WriteMemory(reinterpret_cast<uintptr_t>(&vtbl[16]), &detour, sizeof(detour));
        }
        g_hookedDevice = dev;
        Core::Logger::Info("Hooked IDirect3DDevice9::Reset on device %p.", dev);
    }

    bool CaptureViewportPass(int slot) {
        IDirect3DDevice9* dev = GetD3DDevice();
        if (!dev || slot < 0 || slot > 1) return false;

        IDirect3DSurface9* backRt = nullptr;
        if (FAILED(dev->GetRenderTarget(0, &backRt)) || !backRt) return false;

        D3DSURFACE_DESC desc{};
        backRt->GetDesc(&desc);
        if (desc.Width != g_rtWidth || desc.Height != g_rtHeight || desc.Format != g_rtFormat) {
            for (auto*& tex : g_captureTex) {
                if (tex) { tex->Release(); tex = nullptr; }
            }
            g_rtWidth  = desc.Width;
            g_rtHeight = desc.Height;
            g_rtFormat = desc.Format;
            Core::Logger::Info("SplitScreenRenderer adapted to resolution %ux%u (fmt=%d).", g_rtWidth, g_rtHeight, (int)g_rtFormat);
        }

        if (!g_captureTex[slot]) {
            HRESULT hr = dev->CreateTexture(
                g_rtWidth, g_rtHeight, 1, D3DUSAGE_RENDERTARGET, g_rtFormat, D3DPOOL_DEFAULT, &g_captureTex[slot], nullptr);
            if (FAILED(hr) || !g_captureTex[slot]) {
                Core::Logger::Error("CreateTexture(slot %d, %ux%u) failed: 0x%08lX", slot, g_rtWidth, g_rtHeight, hr);
                backRt->Release();
                return false;
            }
        }

        IDirect3DSurface9* dstSurf = nullptr;
        g_captureTex[slot]->GetSurfaceLevel(0, &dstSurf);
        HRESULT hr = dev->StretchRect(backRt, nullptr, dstSurf, nullptr, D3DTEXF_NONE);
        if (dstSurf) dstSurf->Release();
        backRt->Release();

        if (FAILED(hr)) return false;
        g_captured[slot] = true;
        return true;
    }

    struct TexturedQuadVertex { float x, y, z, rhw, u, v; };
    struct SolidQuadVertex    { float x, y, z, rhw; DWORD color; };

    void ComposeHorizontalSplitScreen() {
        if (!g_captured[0] || !g_captured[1]) return;
        IDirect3DDevice9* dev = GetD3DDevice();
        if (!dev) return;

        if (!g_composeState) {
            dev->CreateStateBlock(D3DSBT_ALL, &g_composeState);
        }
        if (g_composeState) {
            g_composeState->Capture();
        }

        IDirect3DSurface9* rt = nullptr;
        if (FAILED(dev->GetRenderTarget(0, &rt)) || !rt) {
            if (g_composeState) g_composeState->Apply();
            return;
        }
        D3DSURFACE_DESC desc{};
        rt->GetDesc(&desc);
        rt->Release();

        const float W = static_cast<float>(desc.Width);
        const float H = static_cast<float>(desc.Height);
        D3DVIEWPORT9 vp = { 0, 0, desc.Width, desc.Height, 0.0f, 1.0f };
        dev->SetViewport(&vp);
        dev->SetVertexShader(nullptr);
        dev->SetPixelShader(nullptr);
        dev->SetRenderState(D3DRS_ZENABLE, FALSE);
        dev->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
        dev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        dev->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
        dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        dev->SetRenderState(D3DRS_STENCILENABLE, FALSE);
        dev->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
        dev->SetRenderState(D3DRS_FOGENABLE, FALSE);
        dev->SetRenderState(D3DRS_LIGHTING, FALSE);
        dev->SetRenderState(D3DRS_COLORWRITEENABLE, 0xFu);
        dev->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);

        dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
        dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
        dev->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
        dev->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
        dev->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
        dev->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
        dev->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
        dev->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);

        dev->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
        dev->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
        dev->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
        dev->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
        dev->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
        dev->SetSamplerState(0, D3DSAMP_SRGBTEXTURE, FALSE);
        dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX1);

        // Slot 0 = Player 1 (Upper half: 0 .. H/2), Slot 1 = Player 2 (Lower half: H/2 .. H)
        for (int i = 0; i < 2; ++i) {
            float x0 = -0.5f;
            float x1 = W - 0.5f;
            float y0 = (i == 0 ? 0.0f : H * 0.5f) - 0.5f;
            float y1 = (i == 0 ? H * 0.5f : H) - 0.5f;
            TexturedQuadVertex quad[4] = {
                { x0, y0, 0.0f, 1.0f, 0.0f, 0.0f },
                { x1, y0, 0.0f, 1.0f, 1.0f, 0.0f },
                { x0, y1, 0.0f, 1.0f, 0.0f, 1.0f },
                { x1, y1, 0.0f, 1.0f, 1.0f, 1.0f },
            };
            dev->SetTexture(0, g_captureTex[i]);
            dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof(TexturedQuadVertex));
        }

        // Draw crisp horizontal divider line between Player 1 (top) and Player 2 (bottom)
        int divPx = Core::ConfigurationManager::Get().dividerPixels;
        if (divPx > 0) {
            float halfT = static_cast<float>(divPx) * 0.5f;
            float y0 = H * 0.5f - halfT;
            float y1 = H * 0.5f + halfT;
            dev->SetTexture(0, nullptr);
            dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
            dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
            dev->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
            dev->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
            dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
            SolidQuadVertex divQuad[4] = {
                { 0.0f, y0, 0.0f, 1.0f, 0xFF000000u },
                { W,    y0, 0.0f, 1.0f, 0xFF000000u },
                { 0.0f, y1, 0.0f, 1.0f, 0xFF000000u },
                { W,    y1, 0.0f, 1.0f, 0xFF000000u },
            };
            dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, divQuad, sizeof(SolidQuadVertex));
        }

        if (g_composeState) {
            g_composeState->Apply();
        }
    }

    void ComposeGarageSplitScreen(bool valid0, bool valid1) {
        IDirect3DDevice9* dev = GetD3DDevice();
        if (!dev) return;

        if (!g_composeState) {
            dev->CreateStateBlock(D3DSBT_ALL, &g_composeState);
        }
        if (g_composeState) {
            g_composeState->Capture();
        }

        IDirect3DSurface9* rt = nullptr;
        if (FAILED(dev->GetRenderTarget(0, &rt)) || !rt) {
            if (g_composeState) g_composeState->Apply();
            return;
        }
        D3DSURFACE_DESC desc{};
        rt->GetDesc(&desc);
        rt->Release();

        const float W = static_cast<float>(desc.Width);
        const float H = static_cast<float>(desc.Height);
        D3DVIEWPORT9 vp = { 0, 0, desc.Width, desc.Height, 0.0f, 1.0f };
        dev->SetViewport(&vp);
        dev->SetVertexShader(nullptr);
        dev->SetPixelShader(nullptr);
        dev->SetRenderState(D3DRS_ZENABLE, FALSE);
        dev->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
        dev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
        dev->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
        dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
        dev->SetRenderState(D3DRS_STENCILENABLE, FALSE);
        dev->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
        dev->SetRenderState(D3DRS_FOGENABLE, FALSE);
        dev->SetRenderState(D3DRS_LIGHTING, FALSE);
        dev->SetRenderState(D3DRS_COLORWRITEENABLE, 0xFu);
        dev->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);

        dev->SetTextureStageState(0, D3DTSS_TEXCOORDINDEX, 0);
        dev->SetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
        dev->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
        dev->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);

        dev->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
        dev->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
        dev->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
        dev->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
        dev->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
        dev->SetSamplerState(0, D3DSAMP_SRGBTEXTURE, FALSE);

        const bool valid[2] = { valid0 && g_captureTex[0] != nullptr, valid1 && g_captureTex[1] != nullptr };
        for (int i = 0; i < 2; ++i) {
            const float x0 = -0.5f;
            const float x1 = W - 0.5f;
            const float y0 = (i == 0 ? 0.0f : H * 0.5f) - 0.5f;
            const float y1 = (i == 0 ? H * 0.5f : H) - 0.5f;
            if (valid[i]) {
                dev->SetTexture(0, g_captureTex[i]);
                dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
                dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
                dev->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
                dev->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
                dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_TEX1);
                TexturedQuadVertex quad[4] = {
                    { x0, y0, 0.0f, 1.0f, 0.0f, 0.0f },
                    { x1, y0, 0.0f, 1.0f, 1.0f, 0.0f },
                    { x0, y1, 0.0f, 1.0f, 0.0f, 1.0f },
                    { x1, y1, 0.0f, 1.0f, 1.0f, 1.0f },
                };
                dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, quad, sizeof(TexturedQuadVertex));
            } else {
                dev->SetTexture(0, nullptr);
                dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
                dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
                dev->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
                dev->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
                dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
                SolidQuadVertex fill[4] = {
                    { x0, y0, 0.0f, 1.0f, 0xFF0E1014u },
                    { x1, y0, 0.0f, 1.0f, 0xFF0E1014u },
                    { x0, y1, 0.0f, 1.0f, 0xFF0E1014u },
                    { x1, y1, 0.0f, 1.0f, 0xFF0E1014u },
                };
                dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, fill, sizeof(SolidQuadVertex));
            }
        }

        // Sleek EA carbon divider + amber hairline accent across the split boundary
        const int divPx = Core::ConfigurationManager::Get().dividerPixels > 0
                              ? Core::ConfigurationManager::Get().dividerPixels
                              : 4;
        const float halfT = static_cast<float>(divPx) * 0.5f;
        const float dy0   = H * 0.5f - halfT;
        const float dy1   = H * 0.5f + halfT;
        dev->SetTexture(0, nullptr);
        dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
        dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
        dev->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
        dev->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
        dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
        SolidQuadVertex divQuad[4] = {
            { 0.0f, dy0, 0.0f, 1.0f, 0xFF08090Cu },
            { W,    dy0, 0.0f, 1.0f, 0xFF08090Cu },
            { 0.0f, dy1, 0.0f, 1.0f, 0xFF08090Cu },
            { W,    dy1, 0.0f, 1.0f, 0xFF08090Cu },
        };
        dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, divQuad, sizeof(SolidQuadVertex));

        SolidQuadVertex accentLine[4] = {
            { 0.0f, H * 0.5f - 0.5f, 0.0f, 1.0f, 0xFFFFB830u },
            { W,    H * 0.5f - 0.5f, 0.0f, 1.0f, 0xFFFFB830u },
            { 0.0f, H * 0.5f + 0.5f, 0.0f, 1.0f, 0xFFFFB830u },
            { W,    H * 0.5f + 0.5f, 0.0f, 1.0f, 0xFFFFB830u },
        };
        dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, accentLine, sizeof(SolidQuadVertex));

        if (g_composeState) {
            g_composeState->Apply();
        }
    }

    // ------------------------------------------------------------------------
    // Dual Independent Per-Player Minimaps (Top Half P1 + Bottom Half P2)
    // ------------------------------------------------------------------------
    struct PolyTransform { float cx, cy, scale, tx, ty; };
    PolyTransform       g_xfP1{}, g_xfP2{};
    const PolyTransform* g_activeXf        = nullptr;
    int                 g_fePassMode       = 0; // 0 = normal, 1 = Pass A (P1 HUD+Map), 2 = Pass B (P2 Map), 3 = Single Icon
    uint8_t*            g_minimap          = nullptr;
    uint8_t*            g_measuredForMap   = nullptr;
    int                 g_measureSamples   = 0;
    float               g_sumCx = 0.0f, g_sumCy = 0.0f, g_sumR = 0.0f;
    float               g_mapCx = 74.0f, g_mapCy = 240.0f, g_mapR = 63.0f;
    float               g_mapMinX = 0.0f, g_mapMaxX = 0.0f, g_mapMinY = 0.0f, g_mapMaxY = 0.0f;
    float               g_arMinX = 0.0f, g_arMaxX = 0.0f, g_arMinY = 0.0f, g_arMaxY = 0.0f;
    bool                g_measuringPiece   = false;
    bool                g_measuringArrow   = false;
    bool                g_haveBounds       = false;
    bool                g_insideOurMMUpd   = false;
    void*               g_mmObjSet[512]    = {};
    int                 g_mmObjCount       = 0;
    void*               g_singleIconObj    = nullptr;
    const PolyTransform* g_singleIconXf    = nullptr;

    short               g_tilesP1[4]       = { -1, -1, -1, -1 };
    short               g_tilesP2[4]       = { -1, -1, -1, -1 };
    uintptr_t           g_origGIRenderObj  = 0x00516630;
    uintptr_t           g_origMMUpdate     = 0x0059DB50;
    uintptr_t           g_origMMDtor       = 0x005A6520;
    uintptr_t           g_origUncompress   = 0x005672F0;
    uintptr_t           g_origPoly3        = 0x006D1260;
    uintptr_t           g_origPoly4        = 0x006D1930;
    void*               g_origFESetVec2    = nullptr;
    void*               g_origFESetVec3    = nullptr;

    void __fastcall Hook_FESetVec2(void* feObj, void*, int attr, const float* xy, bool rel) {
        if (!feObj || !xy) return;
        using Fn = void(__thiscall*)(void*, int, const float*, bool);
        reinterpret_cast<Fn>(g_origFESetVec2)(feObj, attr, xy, rel);
    }

    void __fastcall Hook_FESetVec3(void* feObj, void*, int attr, const float* xyz, bool rel) {
        if (!feObj || !xyz) return;
        using Fn = void(__thiscall*)(void*, int, const float*, bool);
        reinterpret_cast<Fn>(g_origFESetVec3)(feObj, attr, xyz, rel);
    }

    void CollectMinimapObjects(void* obj, int depth) {
        if (!obj || g_mmObjCount >= 512 || depth > 6) return;
        g_mmObjSet[g_mmObjCount++] = obj;
        if (Game::MemField<int>(obj, 0x18) == 5) { // FEGroup
            int childCount = Game::MemField<int>(obj, 0x60);
            uint8_t* child = Game::MemField<uint8_t*>(obj, 0x64);
            for (int i = 0; i < childCount && child && i < 256; ++i) {
                CollectMinimapObjects(child, depth + 1);
                child = Game::MemField<uint8_t*>(child, 0x04);
            }
        }
    }

    void BuildMinimapObjectSet() {
        g_mmObjCount = 0;
        if (!g_minimap) return;
        uint8_t* head = g_minimap + 0x08;
        uint8_t* node = Game::MemField<uint8_t*>(head, 0x00);
        for (int i = 0; node && node != head && i < 400; ++i) {
            CollectMinimapObjects(Game::MemField<void*>(node, 0x08), 0);
            node = Game::MemField<uint8_t*>(node, 0x00);
        }
    }

    bool IsInMinimapSet(void* obj) {
        for (int i = 0; i < g_mmObjCount; ++i) {
            if (g_mmObjSet[i] == obj) return true;
        }
        return false;
    }

    bool IsMapTilePiece(void* obj) {
        for (int i = 0; i < 4; ++i) {
            if (Game::MemField<void*>(g_minimap, 0x3C + i * 4) == obj) return true;
        }
        return false;
    }

    bool IsMapPlayerArrow(void* obj) {
        return Game::MemField<void*>(g_minimap, 0x90) == obj;
    }

    void TransformFEQuad(float* poly, float* savedXY) {
        for (int v = 0; v < 4; ++v) {
            float& x = poly[v * 4 + 0];
            float& y = poly[v * 4 + 1];
            savedXY[v * 2 + 0] = x;
            savedXY[v * 2 + 1] = y;
            if (g_measuringArrow) {
                if (x < g_arMinX) g_arMinX = x;
                if (x > g_arMaxX) g_arMaxX = x;
                if (y < g_arMinY) g_arMinY = y;
                if (y > g_arMaxY) g_arMaxY = y;
            }
            if (g_measuringPiece) {
                if (x < g_mapMinX) g_mapMinX = x;
                if (x > g_mapMaxX) g_mapMaxX = x;
                if (y < g_mapMinY) g_mapMinY = y;
                if (y > g_mapMaxY) g_mapMaxY = y;
            }
            x = g_activeXf->tx + (x - g_activeXf->cx) * g_activeXf->scale;
            y = g_activeXf->ty + (y - g_activeXf->cy) * g_activeXf->scale;
        }
    }

    void RestoreFEQuad(float* poly, const float* savedXY) {
        for (int v = 0; v < 4; ++v) {
            poly[v * 4 + 0] = savedXY[v * 2 + 0];
            poly[v * 4 + 1] = savedXY[v * 2 + 1];
        }
    }

    bool g_carSelectFeSplit = false;
    void* g_origViewCalcMatrices = nullptr;

    void __fastcall Hook_ViewCalcMatrices(
        float* plat, void*, void* view, uint32_t a, uint32_t farZBits, uint32_t b, uint32_t c) {
        using Fn = void(__thiscall*)(float*, void*, uint32_t, uint32_t, uint32_t, uint32_t);
        reinterpret_cast<Fn>(g_origViewCalcMatrices)(plat, view, a, farZBits, b, c);
        const bool splitGarageActive =
            (Garage::SplitCarSelect::IsActive() && !Garage::SplitCarSelect::IsInSubDialog()) ||
            (Garage::SplitCustomizeShop::IsActive() && !Garage::SplitCustomizeShop::IsInSubDialog());
        if (splitGarageActive) {
            const uintptr_t viewAddr = reinterpret_cast<uintptr_t>(view);
            if (viewAddr == Addr::kEViewsBase || viewAddr == Addr::kEViewsBase + 0x70u) {
                CameraManager::ApplyHorizontalSplitToPlatMatrices(plat, 0.55f);
            }
        }
    }

    void TransformCarSelectFEQuad(float* poly, float* savedXY) {
        float minX = poly[0], maxX = poly[0];
        for (int v = 0; v < 4; ++v) {
            const float x = poly[v * 4 + 0];
            savedXY[v * 2 + 0] = x;
            savedXY[v * 2 + 1] = poly[v * 4 + 1];
            if (x < minX) minX = x;
            if (x > maxX) maxX = x;
        }
        const float width = maxX - minX;
        const float cx    = (minX + maxX) * 0.5f;
        if (width <= 460.0f) {
            const bool rightCluster = (cx >= 410.0f);
            for (int v = 0; v < 4; ++v) {
                float x = poly[v * 4 + 0];
                poly[v * 4 + 0] = rightCluster ? (640.0f - (640.0f - x) * 0.66f) : (x * 0.66f);
            }
        }
    }

    void __cdecl Hook_PolyRender3(float* poly, void* tex, int flags) {
        using Fn = void(__cdecl*)(float*, void*, int);
        if (!poly) {
            reinterpret_cast<Fn>(g_origPoly3)(poly, tex, flags);
            return;
        }
        if (g_activeXf) {
            float saved[8];
            TransformFEQuad(poly, saved);
            reinterpret_cast<Fn>(g_origPoly3)(poly, tex, flags);
            RestoreFEQuad(poly, saved);
            return;
        }
        if (g_carSelectFeSplit) {
            float saved[8];
            TransformCarSelectFEQuad(poly, saved);
            reinterpret_cast<Fn>(g_origPoly3)(poly, tex, flags);
            RestoreFEQuad(poly, saved);
            return;
        }
        reinterpret_cast<Fn>(g_origPoly3)(poly, tex, flags);
    }

    void __cdecl Hook_PolyRender4(float* poly, void* tex, void* mask, int flags) {
        using Fn = void(__cdecl*)(float*, void*, void*, int);
        if (!poly) {
            reinterpret_cast<Fn>(g_origPoly4)(poly, tex, mask, flags);
            return;
        }
        if (g_activeXf) {
            float saved[8];
            TransformFEQuad(poly, saved);
            reinterpret_cast<Fn>(g_origPoly4)(poly, tex, mask, flags);
            RestoreFEQuad(poly, saved);
            return;
        }
        if (g_carSelectFeSplit) {
            float saved[8];
            TransformCarSelectFEQuad(poly, saved);
            reinterpret_cast<Fn>(g_origPoly4)(poly, tex, mask, flags);
            RestoreFEQuad(poly, saved);
            return;
        }
        reinterpret_cast<Fn>(g_origPoly4)(poly, tex, mask, flags);
    }

    void __fastcall Hook_GIRenderObject(void* gi, void*, void* obj) {
        using Fn = void(__thiscall*)(void*, void*);
        if (g_fePassMode == 0) {
            reinterpret_cast<Fn>(g_origGIRenderObj)(gi, obj);
            return;
        }
        if (g_fePassMode == 3) {
            if (obj != g_singleIconObj) return;
            g_activeXf = g_singleIconXf;
            Game::MemField<uint32_t>(obj, 0x1C) |= 0x2000000u;
            reinterpret_cast<Fn>(g_origGIRenderObj)(gi, obj);
            g_activeXf = nullptr;
            return;
        }
        bool inMap = IsInMinimapSet(obj);
        if (g_fePassMode == 2 && !inMap) return;
        if (inMap) {
            g_activeXf       = (g_fePassMode == 1) ? &g_xfP1 : &g_xfP2;
            g_measuringPiece = (g_fePassMode == 1) && IsMapTilePiece(obj);
            g_measuringArrow = (g_fePassMode == 1) && IsMapPlayerArrow(obj);
            Game::MemField<uint32_t>(obj, 0x1C) |= 0x2000000u;
        }
        reinterpret_cast<Fn>(g_origGIRenderObj)(gi, obj);
        g_activeXf       = nullptr;
        g_measuringPiece = false;
        g_measuringArrow = false;
    }

    void* __fastcall Hook_MinimapDtor(uint8_t* mm, void*, uint32_t flags) {
        if (mm == g_minimap) g_minimap = nullptr;
        if (mm == g_measuredForMap) g_measuredForMap = nullptr;
        using Fn = void*(__thiscall*)(void*, uint32_t);
        return reinterpret_cast<Fn>(g_origMMDtor)(mm, flags);
    }

    void __fastcall Hook_MinimapUpdate(void* mm, void*, void* player) {
        if (!mm || !player) return;
        // Defensive guard: skip tile UV updates if any TRACK_MAP1..4 FEImage pointer is missing
        for (int i = 0; i < 4; ++i) {
            if (!Game::MemField<void*>(mm, 0x3C + i * 4)) return;
        }
        using Fn = void(__thiscall*)(void*, void*);
        reinterpret_cast<Fn>(g_origMMUpdate)(mm, player);
        if (g_insideOurMMUpd) return;
        int n = Game::MemAt<int>(Addr::kLocalPlayerCount);
        void** pl = Game::MemAt<void**>(Addr::kLocalPlayerListPtr);
        if (Game::MemAt<int>(Addr::kSimUserMode) == 1 && n >= 2 && pl && player == pl[0]) {
            g_minimap = static_cast<uint8_t*>(mm);
        }
    }

    void __fastcall Hook_UncompressMaps(void* mgr, void*, short* list, int count) {
        using Fn = void(__thiscall*)(void*, short*, int);
        if (!Core::ConfigurationManager::Get().separateMinimaps ||
            Game::MemAt<int>(Addr::kSimUserMode) != 1 || count != 4) {
            reinterpret_cast<Fn>(g_origUncompress)(mgr, list, count);
            return;
        }
        short* mine  = g_insideOurMMUpd ? g_tilesP2 : g_tilesP1;
        short* other = g_insideOurMMUpd ? g_tilesP1 : g_tilesP2;
        std::memcpy(mine, list, 4 * sizeof(short));
        short merged[8];
        int k = 0;
        for (int i = 0; i < 4; ++i) merged[k++] = list[i];
        for (int i = 0; i < 4; ++i) {
            if (other[i] < 0) continue;
            bool dup = false;
            for (int j = 0; j < k; ++j) {
                if (merged[j] == other[i]) { dup = true; break; }
            }
            if (!dup) merged[k++] = other[i];
        }
        reinterpret_cast<Fn>(g_origUncompress)(mgr, merged, k);
    }

    bool IsDualMinimapReady() {
        if (!Core::ConfigurationManager::Get().separateMinimaps || !g_minimap) return false;
        if (Game::MemAt<int>(Addr::kSimUserMode) != 1) return false;
        if (Game::MemAt<int>(Addr::kGameFlowState) != static_cast<int>(Game::FlowState::InGame)) return false;
        int n = Game::MemAt<int>(Addr::kLocalPlayerCount);
        void** pl = Game::MemAt<void**>(Addr::kLocalPlayerListPtr);
        if (n < 2 || !pl || !pl[0] || !pl[n - 1]) return false;
        const auto* visMask = reinterpret_cast<const uint32_t*>(g_minimap + 0x18);
        return ((visMask[2] & visMask[0]) | (visMask[3] & visMask[1])) != 0;
    }

    void DrawDynamicMinimapBlips(const PolyTransform* xf) {
        if (!g_minimap) return;
        uint8_t* blipObj = Game::MemField<uint8_t*>(g_minimap, 0x94);
        if (!blipObj) return;
        void* cFEng = Game::MemAt<void*>(Addr::kFEngInstancePtr);
        if (!cFEng) return;
        void* fEngine = *reinterpret_cast<void**>(cFEng);
        if (!fEngine) return;

        using GetColFn = uint32_t(__cdecl*)(void*);
        using SetColFn = void(__cdecl*)(void*, uint32_t);
        using GetVecFn = void(__cdecl*)(float*, float*, void*);
        using UpdArtFn = void(__thiscall*)(void*, float*, float*, void*, bool);
        using IsVisFn  = bool(__cdecl*)(void*);
        using EngDrawFn = void(__thiscall*)(void*);

        uint32_t savedCol = reinterpret_cast<GetColFn>(0x0051A180)(blipObj);

        // 1. AI Racers (list 3)
        uint8_t** aiList = Game::MemAt<uint8_t**>(Addr::kAIRacerListPtr);
        int aiCount      = Game::MemAt<int>(Addr::kAIRacerListCount);
        if (aiList && aiCount > 0 && aiCount <= 16) {
            for (int i = 0; i < aiCount; ++i) {
                uint8_t* veh = aiList[i];
                if (!veh) continue;
                void** vt = *reinterpret_cast<void***>(veh);
                if (!reinterpret_cast<bool(__thiscall*)(void*)>(vt[0x88 / 4])(veh)) continue;
                void* sim = reinterpret_cast<void*(__thiscall*)(void*)>(vt[1])(veh);
                if (!sim) continue;
                float pos[2], dir[2];
                reinterpret_cast<GetVecFn>(0x00579840)(pos, dir, sim);
                reinterpret_cast<SetColFn>(0x005157E0)(blipObj, (savedCol & 0xFF000000u) | 0xFF9820u);
                reinterpret_cast<UpdArtFn>(0x005675D0)(g_minimap, pos, dir, blipObj, false);
                if (!reinterpret_cast<IsVisFn>(0x00564AD0)(blipObj)) continue;
                g_singleIconObj = blipObj;
                g_singleIconXf  = xf;
                g_fePassMode    = 3;
                reinterpret_cast<EngDrawFn>(0x005BE800)(fEngine);
                g_fePassMode    = 0;
                g_singleIconObj = nullptr;
            }
        }

        // 2. Active Police Vehicles (list 4 — alternating flashing red/blue)
        uint8_t** copList = Game::MemAt<uint8_t**>(Addr::kAICopListPtr);
        int copCount      = Game::MemAt<int>(Addr::kAICopListCount);
        bool flashRed     = ((GetTickCount() / 120u) & 1u) != 0;
        if (copList && copCount > 0 && copCount <= 32) {
            for (int i = 0; i < copCount; ++i) {
                uint8_t* veh = copList[i];
                if (!veh) continue;
                void** vt = *reinterpret_cast<void***>(veh);
                if (!reinterpret_cast<bool(__thiscall*)(void*)>(vt[0x88 / 4])(veh)) continue;
                void* sim = reinterpret_cast<void*(__thiscall*)(void*)>(vt[1])(veh);
                if (!sim) continue;
                float pos[2], dir[2];
                reinterpret_cast<GetVecFn>(0x00579840)(pos, dir, sim);
                uint32_t rgb = (((i & 1) != 0) ^ flashRed) ? 0xFF2020u : 0x3068FFu;
                reinterpret_cast<SetColFn>(0x005157E0)(blipObj, (savedCol & 0xFF000000u) | rgb);
                reinterpret_cast<UpdArtFn>(0x005675D0)(g_minimap, pos, dir, blipObj, false);
                if (!reinterpret_cast<IsVisFn>(0x00564AD0)(blipObj)) continue;
                g_singleIconObj = blipObj;
                g_singleIconXf  = xf;
                g_fePassMode    = 3;
                reinterpret_cast<EngDrawFn>(0x005BE800)(fEngine);
                g_fePassMode    = 0;
                g_singleIconObj = nullptr;
            }
        }

        reinterpret_cast<SetColFn>(0x005157E0)(blipObj, savedCol);
    }

    void RenderFrontEndWithDualMinimaps(void* feMgr) {
        int n = Game::MemAt<int>(Addr::kLocalPlayerCount);
        void** pl = Game::MemAt<void**>(Addr::kLocalPlayerListPtr);
        void* p1 = pl[0];
        void* p2 = pl[n - 1];

        BuildMinimapObjectSet();
        if (g_measuredForMap != g_minimap) {
            g_measuredForMap = g_minimap;
            g_measureSamples = 0;
            g_sumCx = g_sumCy = g_sumR = 0.0f;
        }
        if (g_haveBounds && g_measureSamples < 30) {
            bool hasArrow = g_arMaxX > g_arMinX;
            float cx = hasArrow ? (g_arMinX + g_arMaxX) * 0.5f : (g_mapMinX + g_mapMaxX) * 0.5f;
            float cy = hasArrow ? (g_arMinY + g_arMaxY) * 0.5f : (g_mapMinY + g_mapMaxY) * 0.5f;
            float r  = (g_mapMaxY - g_mapMinY) * 0.5f;
            if (r > 10.0f && r < 200.0f) {
                g_sumCx += cx; g_sumCy += cy; g_sumR += r;
                ++g_measureSamples;
                g_mapCx = g_sumCx / g_measureSamples;
                g_mapCy = g_sumCy / g_measureSamples;
                g_mapR  = g_sumR  / g_measureSamples;
            }
        }

        const float scale  = Core::ConfigurationManager::Get().minimapScale;
        const float radius = g_mapR * scale;
        const float margin = 6.0f;
        // FE coordinate space is 640x480: upper half is y=[0..240], lower half is y=[240..480]
        g_xfP1 = { g_mapCx, g_mapCy, scale, g_mapCx, 240.0f - radius - margin };
        g_xfP2 = { g_mapCx, g_mapCy, scale, g_mapCx, 480.0f - radius - margin };

        // Pass A: Full FE + Player 1 Minimap in upper half
        g_mapMinX = g_mapMinY = 1e9f; g_mapMaxX = g_mapMaxY = -1e9f;
        g_arMinX  = g_arMinY  = 1e9f; g_arMaxX  = g_arMaxY  = -1e9f;
        g_fePassMode = 1;
        reinterpret_cast<void(__thiscall*)(void*)>(g_origFERender)(feMgr);
        g_fePassMode = 0;
        g_haveBounds = (g_mapMaxX > g_mapMinX);
        DrawDynamicMinimapBlips(&g_xfP1);

        // Pass B: Player 2 Minimap only in lower half (swap pl[0]/pl[n-1] so P2's map marks P1 as partner!)
        g_insideOurMMUpd = true;
        pl[0] = p2; pl[n - 1] = p1;
        reinterpret_cast<void(__thiscall*)(void*, void*)>(g_origMMUpdate)(g_minimap, p2);
        pl[0] = p1; pl[n - 1] = p2;

        void* cFEng = Game::MemAt<void*>(Addr::kFEngInstancePtr);
        if (cFEng && *reinterpret_cast<void**>(cFEng)) {
            g_fePassMode = 2;
            reinterpret_cast<void(__thiscall*)(void*)>(0x005BE800)(*reinterpret_cast<void**>(cFEng));
            g_fePassMode = 0;
            DrawDynamicMinimapBlips(&g_xfP2);
        }

        // Restore Player 1 minimap state cleanly for game simulation
        reinterpret_cast<void(__thiscall*)(void*, void*)>(g_origMMUpdate)(g_minimap, p1);
        g_insideOurMMUpd = false;
    }

    // ------------------------------------------------------------------------
    // Quick Race Split-Screen Menu Option & Car Stable Helper
    // ------------------------------------------------------------------------
    void* g_qrSplitVtbl[2] = {};

    void __fastcall SplitScreenMenu_React(void*, void*, const char*, uint32_t data, void*, uint32_t, uint32_t) {
        if (data == 0x0C407210u /*BUTTON_PRESSED*/) {
            Game::MemAt<int>(Addr::kQRMode) = 2;
            uint8_t* db = Game::MemAt<uint8_t*>(Addr::kFEDatabasePtr);
            int p2Port = Input::InputRouter::GetPlayerIOModulePort(1);
            if (db && p2Port >= 0) {
                Game::MemField<int8_t>(db, Game::FEDBOff::kJoyPort1) = static_cast<int8_t>(p2Port);
            }
            CameraManager::ApplySplitScreenNearCameras();
            Core::Logger::Info("Quick Race Split-Screen selected (P2 port=%d).", p2Port);
        }
    }

    void __fastcall Hook_QRMenuAddOption(void* menu, void*, void* customRaceOpt) {
        using AddOptFn   = void(__thiscall*)(void*, void*);
        using CtorFn     = void*(__thiscall*)(void*, uint32_t, uint32_t, uint32_t);
        using GameNewFn  = void*(__cdecl*)(size_t);

        reinterpret_cast<AddOptFn>(g_origQRAddOpt)(menu, customRaceOpt);
        CameraManager::RestoreSinglePlayerCamera();

        if (!g_qrSplitVtbl[0]) {
            g_qrSplitVtbl[0] = reinterpret_cast<void**>(Addr::kVtblCustomRace)[0];
            g_qrSplitVtbl[1] = reinterpret_cast<void*>(&SplitScreenMenu_React);
        }
        void* opt = reinterpret_cast<GameNewFn>(Addr::kFnGameNew)(0x4C);
        if (!opt) return;
        reinterpret_cast<CtorFn>(Addr::kFnIconOptionCtor)(opt, 0xF365B5F5u /*TEX_SPLITSCREEN*/, 0x841D518Au /*STR_SPLITSCREEN*/, 0);
        *reinterpret_cast<void***>(opt) = g_qrSplitVtbl;
        reinterpret_cast<AddOptFn>(Addr::kFnIconScrollerAddOpt)(menu, opt);
    }

    void __fastcall Hook_CreateMPProfile(void* dbSelf, void*, int idx) {
        reinterpret_cast<void(__thiscall*)(void*, int)>(g_origCreateMPProf)(dbSelf, idx);
        if (idx == 1) {
            // Populate P2's Quick Race car select profile with P2's own Co-op Career garage if available, else P1's cars
            uint8_t* db = Game::MemAt<uint8_t*>(Addr::kFEDatabasePtr);
            if (!db) return;
            uint8_t* p0 = Game::MemField<uint8_t*>(db, Game::FEDBOff::kUserProfile0);
            uint8_t* p1 = Game::MemField<uint8_t*>(db, Game::FEDBOff::kUserProfile1);
            if (!p0 || !p1 || p0 == p1) return;

            const auto& p2Ctx = Player::PlayerContext::Get(1);
            bool p2HasCareerCars = false;
            for (int i = 0; i < 200; ++i) {
                const auto* r = p2Ctx.CarStable().CarRecordAt(i);
                if (r && r->handle != 0xFFFFFFFFu) { p2HasCareerCars = true; break; }
            }
            if (p2HasCareerCars) {
                std::memcpy(p1 + Game::ProfileOff::kCarStable, &p2Ctx.CarStable(), Game::ProfileOff::kCarStableSize);
            } else {
                std::memcpy(p1 + Game::ProfileOff::kCarStable, p0 + Game::ProfileOff::kCarStable, Game::ProfileOff::kCarStableSize);
            }
        }
    }

    // ------------------------------------------------------------------------
    // Main Two-Pass Display Hooks
    // ------------------------------------------------------------------------
    void MaybeRefreshPerViewReflections() {
        if (!Core::ConfigurationManager::Get().perPlayerReflections) return;
        int& envLevel = Game::MemAt<int>(Addr::kEnableEnvMap);
        if (envLevel <= 0) return;
        int saved = envLevel;
        envLevel = 3;
        reinterpret_cast<void(__cdecl*)()>(Addr::kFnUpdateEnvMapCameras)();
        envLevel = saved;
    }

    void Hook_DisplayFrameInner() {
        ++g_frameCounter;
        EnsureDeviceResetHooked();
        EnsureBorderlessFullscreenWindow();

        const bool split = SplitScreenRenderer::IsSplitRenderingActive();
        Core::CrashDiagnostics::SetRenderContext(0, g_frameCounter, split);

        // Motion blur blends with the previous frame's backbuffer (which in 2-pass mode was the other player!)
        if (split && g_savedMotionBlur < 0 && !Core::ConfigurationManager::Get().allowMotionBlur) {
            g_savedMotionBlur = Game::MemAt<int>(Addr::kMotionBlurEnable);
            Game::MemAt<int>(Addr::kMotionBlurEnable) = 0;
        } else if (!split && g_savedMotionBlur >= 0) {
            Game::MemAt<int>(Addr::kMotionBlurEnable) = g_savedMotionBlur;
            g_savedMotionBlur = -1;
        }

        if (Game::MemAt<int>(Addr::kSimUserMode) != 1 ||
            Game::MemAt<int>(Addr::kGameFlowState) != static_cast<int>(Game::FlowState::InGame)) {
            g_minimap = nullptr;
        }

        if (split != g_splitWasActive) {
            Core::Logger::Info(
                "Two-camera top/bottom split-screen rendering %s (userMode=%d, flow=%d)",
                split ? "ACTIVE" : "INACTIVE",
                Game::MemAt<int>(Addr::kSimUserMode),
                Game::MemAt<int>(Addr::kGameFlowState));
            g_splitWasActive = split;
        }

        if (!split) {
            g_currentPass = 0;
            reinterpret_cast<void(__cdecl*)()>(g_origDisplayInner)();
            return;
        }

        g_captured[0] = g_captured[1] = false;

        // ---- PASS 1: PLAYER 1 (Upper Screen) ----
        Core::CrashDiagnostics::SetRenderContext(1, g_frameCounter, true);
        CameraManager::RecalculateActiveView1Projection();
        MaybeRefreshPerViewReflections();
        g_currentPass = 1;
        reinterpret_cast<void(__cdecl*)()>(g_origDisplayInner)();
        reinterpret_cast<void(__cdecl*)()>(Addr::kFnPostDisplayFX)();
        reinterpret_cast<void(__cdecl*)(int)>(Addr::kFnDisplayComposite)(0);
        if (!g_captured[0]) {
            CaptureViewportPass(0);
            if (IDirect3DDevice9* dev = GetD3DDevice()) {
                dev->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0, 1.0f, 0);
            }
        }

        // ---- PASS 2: PLAYER 2 (Lower Screen) ----
        Core::CrashDiagnostics::SetRenderContext(2, g_frameCounter, true);
        CameraManager::SwapView1AndView2();
        CameraManager::RecalculateActiveView1Projection();
        MaybeRefreshPerViewReflections();
        g_currentPass = 2;
        reinterpret_cast<void(__cdecl*)(int)>(Addr::kFnDisplayComposite)(1);
        reinterpret_cast<void(__thiscall*)(void*)>(Addr::kFnViewSetupWorldLight)(CameraManager::GetPlayerView(0));
        reinterpret_cast<void(__cdecl*)()>(Addr::kFnResetRenderStates)();
        reinterpret_cast<void(__cdecl*)()>(g_origDisplayInner)();
        CameraManager::SwapView1AndView2();
        CameraManager::RecalculateActiveView1Projection();
        // Outer eDisplayFrame now executes PostDisplayFX + DisplayComposite(0) -> Hook_FERender (Pass 2)!
    }

    void __fastcall Hook_FERender(void* feMgr, void*) {
        if (g_currentPass == 1) {
            CaptureViewportPass(0);
            if (IDirect3DDevice9* dev = GetD3DDevice()) {
                dev->Clear(0, nullptr, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0, 1.0f, 0);
            }
            return;
        }

        if (g_currentPass == 2) {
            if (CaptureViewportPass(1)) {
                ComposeHorizontalSplitScreen();
            }
        }
        g_currentPass = 0;
        Core::CrashDiagnostics::SetRenderContext(0, g_frameCounter, g_splitWasActive);

        const bool carSelectSplit = Garage::SplitCarSelect::IsActive() && !Garage::SplitCarSelect::IsInSubDialog();
        const bool customizeSplit = !carSelectSplit &&
                                    Garage::SplitCustomizeShop::IsActive() &&
                                    !Garage::SplitCustomizeShop::IsInSubDialog();
        if (carSelectSplit) {
            g_carSelectFeSplit = true;
            reinterpret_cast<void(__thiscall*)(void*)>(g_origFERender)(feMgr);
            g_carSelectFeSplit = false;

            if (Garage::SplitCarSelect::ShouldCaptureLiveSlot()) {
                const int liveSlot = Garage::SplitCarSelect::GetLiveRenderSlot();
                if (CaptureViewportPass(liveSlot)) {
                    Garage::SplitCarSelect::OnSlotCaptured(liveSlot);
                }
            }
            ComposeGarageSplitScreen(
                Garage::SplitCarSelect::IsSlotCaptured(0),
                Garage::SplitCarSelect::IsSlotCaptured(1));
        } else if (customizeSplit) {
            // Skip vanilla single-player CustomizeMain 2D menus; backbuffer holds pure 3D car preview!
            if (Garage::SplitCustomizeShop::ShouldCaptureLiveSlot()) {
                const int liveSlot = Garage::SplitCustomizeShop::GetLiveRenderSlot();
                if (CaptureViewportPass(liveSlot)) {
                    Garage::SplitCustomizeShop::OnSlotCaptured(liveSlot);
                }
            }
            ComposeGarageSplitScreen(
                Garage::SplitCustomizeShop::IsSlotCaptured(0),
                Garage::SplitCustomizeShop::IsSlotCaptured(1));
        } else if (IsDualMinimapReady()) {
            RenderFrontEndWithDualMinimaps(feMgr);
        } else {
            reinterpret_cast<void(__thiscall*)(void*)>(g_origFERender)(feMgr);
        }

        for (size_t i = 0; i < g_overlayCallbackCount; ++i) {
            if (g_overlayCallbacks[i]) {
                g_overlayCallbacks[i]();
            }
        }
        PollScreenshotHotkey();
    }
} // namespace

void SplitScreenRenderer::InstallEarlyHooks() {
    // Keep player view active across EVIEWMODE_TWOH / TWOV (0x006CFC09: 75 7D -> 75 37)
    const uint8_t expJne[2] = { 0x75, 0x7D };
    const uint8_t repJne[2] = { 0x75, 0x37 };
    Core::HookManager::PatchBytes("ViewModeSwitchSplit", Addr::kJneViewModeSwitch, repJne, expJne, 2);
}

void SplitScreenRenderer::InstallLateHooks() {
    InstallExpandedFrameMemory();
    InstallTachometerNullGuard();
    Core::HookManager::CreateDetour("FEObject::SetVec2Guard", 0x005B7EE0, reinterpret_cast<void*>(&Hook_FESetVec2), &g_origFESetVec2);
    Core::HookManager::CreateDetour("FEObject::SetVec3Guard", 0x005B7DE0, reinterpret_cast<void*>(&Hook_FESetVec3), &g_origFESetVec3);
    Core::HookManager::CreateDetour("eView::CalcMatrices", Addr::kFnViewCalcMatrices, reinterpret_cast<void*>(&Hook_ViewCalcMatrices), &g_origViewCalcMatrices);
    Core::HookManager::CreateDetour(
        "CompositeCarSkin32Bit",
        Addr::kFnCompositeCarSkin32,
        reinterpret_cast<void*>(&Hook_CompositeCarSkin32),
        reinterpret_cast<void**>(&g_origCompositeCarSkin32));
    CameraManager::InstallLateHooks();

    uintptr_t o;
    if ((o = Core::HookManager::HookCall("eDisplayFrameInner", Addr::kCallDisplayFrameInner, reinterpret_cast<void*>(&Hook_DisplayFrameInner), Addr::kFnDisplayFrameInner))) {
        g_origDisplayInner = o;
    }
    if ((o = Core::HookManager::HookCall("FEManager::Render", Addr::kCallFEManagerRender, reinterpret_cast<void*>(&Hook_FERender), Addr::kFnFEManagerRender))) {
        g_origFERender = o;
    }
    if ((o = Core::HookManager::HookCall("UIQRMainMenu::AddSplitOption", Addr::kCallQRMenuAddOption2, reinterpret_cast<void*>(&Hook_QRMenuAddOption), Addr::kFnIconScrollerAddOpt))) {
        g_origQRAddOpt = o;
    }
    if ((o = Core::HookManager::HookCall("CreateMultiplayerProfile", Addr::kCallCreateMPProfile, reinterpret_cast<void*>(&Hook_CreateMPProfile), Addr::kFnCreateMPProfile))) {
        g_origCreateMPProf = o;
    }

    if ((o = Core::HookManager::HookVtableSlot("GraphicInterface::RenderObject", Addr::kVtblGIRenderObject, reinterpret_cast<void*>(&Hook_GIRenderObject), 0x00516630))) {
        g_origGIRenderObj = o;
    }
    if ((o = Core::HookManager::HookCall("PolyRender3", Addr::kCallPolyRender3, reinterpret_cast<void*>(&Hook_PolyRender3), 0x006D1260))) g_origPoly3 = o;
    if ((o = Core::HookManager::HookCall("PolyRender4", Addr::kCallPolyRender4, reinterpret_cast<void*>(&Hook_PolyRender4), 0x006D1930))) g_origPoly4 = o;
    if (Core::ConfigurationManager::Get().separateMinimaps) {
        if ((o = Core::HookManager::HookCall("Minimap::UncompressMaps", Addr::kCallUncompressMaps, reinterpret_cast<void*>(&Hook_UncompressMaps), 0x005672F0))) g_origUncompress = o;
        if ((o = Core::HookManager::HookVtableSlot("Minimap::Dtor", Addr::kVtblMinimapDtor, reinterpret_cast<void*>(&Hook_MinimapDtor), 0x005A6520))) g_origMMDtor = o;
        if ((o = Core::HookManager::HookVtableSlot("Minimap::Update", Addr::kVtblMinimapUpdate, reinterpret_cast<void*>(&Hook_MinimapUpdate), 0x0059DB50))) g_origMMUpdate = o;
        Core::Logger::Info("Dual per-player split-screen minimaps enabled.");
    } else {
        Core::Logger::Info("SeparateMinimaps=0; using vanilla shared center minimap.");
    }
}

void SplitScreenRenderer::Shutdown() {
    ReleaseD3DDefaultResources();
    for (auto*& buf : g_frameBuffers) {
        if (buf) {
            VirtualFree(buf, 0, MEM_RELEASE);
            buf = nullptr;
        }
    }
}

void SplitScreenRenderer::SanitizeSkinSwatchTable(uint32_t totalPixels, int32_t counts[4], uint32_t indices[4][16]) {
    if (!counts || !indices) return;
    for (int c = 0; c < 4; ++c) {
        int32_t rawCount = counts[c];
        if (rawCount < 0) rawCount = 0;
        if (rawCount > 16) rawCount = 16;

        int32_t kept = 0;
        for (int32_t i = 0; i < rawCount; ++i) {
            const uint32_t idx = indices[c][i];
            if (idx < totalPixels) {
                indices[c][kept++] = idx;
            }
        }
        for (int32_t i = kept; i < 16; ++i) {
            indices[c][i] = 0;
        }
        counts[c] = kept;
    }
}

bool SplitScreenRenderer::IsSplitRenderingActive() {
    if (!Core::ConfigurationManager::Get().enabled) return false;
    if (Game::MemAt<int>(Addr::kSimUserMode) != 1) return false;
    if (Game::MemAt<int>(Addr::kGameFlowState) != static_cast<int>(Game::FlowState::InGame)) return false;
    return CameraManager::AreBothPlayerViewsReady();
}

int SplitScreenRenderer::CurrentFrameIndex() {
    return g_frameCounter;
}

void SplitScreenRenderer::RegisterPostHudCallback(OverlayRenderCallback cb) {
    if (!cb || g_overlayCallbackCount >= kMaxOverlayCallbacks) return;
    g_overlayCallbacks[g_overlayCallbackCount++] = cb;
}

void SplitScreenRenderer::RegisterDeviceResetCallback(DeviceResetCallback cb) {
    if (!cb || g_resetCallbackCount >= kMaxOverlayCallbacks) return;
    g_resetCallbacks[g_resetCallbackCount++] = cb;
}

} // namespace Coop::Render
