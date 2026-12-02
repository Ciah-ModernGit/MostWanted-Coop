#include "ui/NativeUIManager.h"
#include "core/ConfigurationManager.h"
#include "core/Logger.h"
#include "game/GameAddresses.h"
#include "game/GameTypes.h"
#include "garage/GarageManager.h"
#include "garage/SplitCarSelect.h"
#include "garage/SplitCustomizeShop.h"
#include "gameplay/PursuitCoordinator.h"
#include "input/InputRouter.h"
#include "player/PlayerContext.h"
#include "render/SplitScreenRenderer.h"
#include "world/CareerManager.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <d3d9.h>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace Coop::UI {

namespace {
    constexpr int kAtlasSize  = 512;
    constexpr int kFirstChar  = 32;
    constexpr int kLastChar   = 126;
    constexpr int kGlyphCount = kLastChar - kFirstChar + 1;

    struct GlyphMetric {
        float u0, v0, u1, v1;
        float widthPx;
        float heightPx;
        float advancePx;
    };

    IDirect3DTexture9*    g_fontAtlasTex   = nullptr;
    IDirect3DStateBlock9* g_uiStateBlock   = nullptr;
    IDirect3DDevice9*     g_fontDevice     = nullptr;
    GlyphMetric           g_glyphs[kGlyphCount]{};
    float                 g_fontLineHeight = 22.0f;
    bool                  g_atlasFailed    = false;

    char                  g_bannerText[160] = {};
    DWORD                 g_bannerUntilMs   = 0;

    struct ControllerToast {
        char     title[64]      = {};
        char     deviceLine[96] = {};
        char     statusLine[96] = {};
        DWORD    accentArgb     = 0xFFFFB830u;
        bool     connected      = true;
        DWORD    startMs        = 0;
        DWORD    durationMs     = 4000;
        bool     active         = false;
    };

    constexpr int   kMaxToastQueue = 4;
    ControllerToast g_toasts[kMaxToastQueue]{};
    int             g_toastCount = 0;

    DWORD ScaleAlpha(DWORD argb, float factor) {
        if (factor <= 0.0f) return argb & 0x00FFFFFFu;
        if (factor >= 1.0f) return argb;
        const uint32_t a = (argb >> 24) & 0xFFu;
        const uint32_t na = static_cast<uint32_t>(static_cast<float>(a) * factor);
        return (na << 24) | (argb & 0x00FFFFFFu);
    }

    float Clamp01(float v) {
        return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
    }

    void AdvanceToastQueue(DWORD nowMs) {
        while (g_toastCount > 0) {
            ControllerToast& head = g_toasts[0];
            if (!head.active) {
                head.active  = true;
                head.startMs = nowMs;
            }
            if (static_cast<int32_t>(nowMs - (head.startMs + head.durationMs)) >= 0) {
                for (int i = 1; i < g_toastCount; ++i) {
                    g_toasts[i - 1] = g_toasts[i];
                }
                g_toasts[--g_toastCount] = {};
                if (g_toastCount > 0) {
                    g_toasts[0].active  = true;
                    g_toasts[0].startMs = nowMs;
                }
            } else {
                break;
            }
        }
    }

    struct UIQuadVertex {
        float x, y, z, rhw;
        DWORD color;
    };

    struct UITextVertex {
        float x, y, z, rhw;
        DWORD color;
        float u, v;
    };

    // NFSMW Authentic Palette (ARGB)
    constexpr DWORD kColBgDark      = 0xCC0D0F12u;
    constexpr DWORD kColBgHeader    = 0xE0181510u;
    constexpr DWORD kColGold        = 0xFFFFB830u;
    constexpr DWORD kColGoldBright  = 0xFFFFE298u;
    constexpr DWORD kColSteel       = 0xFFB8C0C8u;
    constexpr DWORD kColRedAlert    = 0xFFFF2A2Au;
    constexpr DWORD kColBluePolice  = 0xFF388CFFu;
    constexpr DWORD kColBarTrack    = 0xAA22262Cu;

    IDirect3DDevice9* GetD3DDevice() {
        return Game::MemAt<IDirect3DDevice9*>(Addr::kD3DDevicePtr);
    }

    bool EnsureFontAtlas(IDirect3DDevice9* dev) {
        if (!dev || g_atlasFailed) return false;
        if (g_fontAtlasTex && g_fontDevice == dev) return true;

        if (g_fontAtlasTex) {
            g_fontAtlasTex->Release();
            g_fontAtlasTex = nullptr;
        }
        g_fontDevice = dev;

        HDC screenDc = GetDC(nullptr);
        HDC memDc    = CreateCompatibleDC(screenDc);
        if (screenDc) ReleaseDC(nullptr, screenDc);
        if (!memDc) {
            g_atlasFailed = true;
            return false;
        }

        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth       = kAtlasSize;
        bmi.bmiHeader.biHeight      = -kAtlasSize; // top-down DIB
        bmi.bmiHeader.biPlanes      = 1;
        bmi.bmiHeader.biBitCount    = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        uint32_t* dibPixels = nullptr;
        HBITMAP hBmp = CreateDIBSection(memDc, &bmi, DIB_RGB_COLORS, reinterpret_cast<void**>(&dibPixels), nullptr, 0);
        if (!hBmp || !dibPixels) {
            if (hBmp) DeleteObject(hBmp);
            DeleteDC(memDc);
            g_atlasFailed = true;
            return false;
        }

        HGDIOBJ oldBmp = SelectObject(memDc, hBmp);
        std::memset(dibPixels, 0, kAtlasSize * kAtlasSize * sizeof(uint32_t));

        HFONT hFont = CreateFontA(
            -22, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
            ANSI_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
            ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS,
            "Bahnschrift SemiBold Condensed");
        if (!hFont) {
            hFont = CreateFontA(
                -21, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE,
                ANSI_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS,
                "Arial");
        }

        HGDIOBJ oldFont = SelectObject(memDc, hFont);
        SetBkMode(memDc, TRANSPARENT);
        SetTextColor(memDc, RGB(255, 255, 255));

        TEXTMETRICA tm{};
        GetTextMetricsA(memDc, &tm);
        g_fontLineHeight = static_cast<float>(tm.tmHeight > 0 ? tm.tmHeight : 22);

        int penX = 4;
        int penY = 4;
        int rowH = (tm.tmHeight > 0 ? tm.tmHeight : 22) + 8;

        for (int ch = kFirstChar; ch <= kLastChar; ++ch) {
            char s[2] = { static_cast<char>(ch), '\0' };
            SIZE sz{};
            GetTextExtentPoint32A(memDc, s, 1, &sz);
            int w = (sz.cx > 0 ? sz.cx : 8) + 4;
            int h = (sz.cy > 0 ? sz.cy : 22) + 2;

            if (penX + w + 4 >= kAtlasSize) {
                penX = 4;
                penY += rowH;
            }
            if (penY + h + 4 >= kAtlasSize) break;

            TextOutA(memDc, penX + 1, penY + 1, s, 1);

            GlyphMetric& gm = g_glyphs[ch - kFirstChar];
            gm.u0        = static_cast<float>(penX) / static_cast<float>(kAtlasSize);
            gm.v0        = static_cast<float>(penY) / static_cast<float>(kAtlasSize);
            gm.u1        = static_cast<float>(penX + w) / static_cast<float>(kAtlasSize);
            gm.v1        = static_cast<float>(penY + h) / static_cast<float>(kAtlasSize);
            gm.widthPx   = static_cast<float>(w);
            gm.heightPx  = static_cast<float>(h);
            gm.advancePx = static_cast<float>(sz.cx > 0 ? sz.cx : 7) + 1.0f;

            penX += w + 4;
        }
        GdiFlush();

        HRESULT hr = dev->CreateTexture(
            kAtlasSize, kAtlasSize, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &g_fontAtlasTex, nullptr);
        if (SUCCEEDED(hr) && g_fontAtlasTex) {
            D3DLOCKED_RECT lr{};
            if (SUCCEEDED(g_fontAtlasTex->LockRect(0, &lr, nullptr, 0))) {
                for (int y = 0; y < kAtlasSize; ++y) {
                    auto* dstRow = reinterpret_cast<uint32_t*>(static_cast<uint8_t*>(lr.pBits) + y * lr.Pitch);
                    const uint32_t* srcRow = dibPixels + y * kAtlasSize;
                    for (int x = 0; x < kAtlasSize; ++x) {
                        uint32_t px = srcRow[x];
                        uint32_t lum = ((px & 0xFFu) + ((px >> 8) & 0xFFu) + ((px >> 16) & 0xFFu)) / 3u;
                        dstRow[x] = (lum << 24) | 0x00FFFFFFu;
                    }
                }
                g_fontAtlasTex->UnlockRect(0);
            }
        } else {
            g_atlasFailed = true;
        }

        SelectObject(memDc, oldFont);
        SelectObject(memDc, oldBmp);
        if (hFont) DeleteObject(hFont);
        DeleteObject(hBmp);
        DeleteDC(memDc);

        return g_fontAtlasTex != nullptr;
    }

    void DrawSolidRect(IDirect3DDevice9* dev, float x0, float y0, float x1, float y1, DWORD color) {
        dev->SetTexture(0, nullptr);
        dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
        dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
        dev->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
        dev->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
        dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE);

        UIQuadVertex q[4] = {
            { x0, y0, 0.0f, 1.0f, color },
            { x1, y0, 0.0f, 1.0f, color },
            { x0, y1, 0.0f, 1.0f, color },
            { x1, y1, 0.0f, 1.0f, color },
        };
        dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, q, sizeof(UIQuadVertex));
    }

    void DrawBorderedPanel(IDirect3DDevice9* dev, float x0, float y0, float x1, float y1, DWORD bgCol, DWORD accentCol, float borderPx) {
        DrawSolidRect(dev, x0, y0, x1, y1, bgCol);
        // Top & bottom NFSMW bevel accents
        DrawSolidRect(dev, x0, y0, x1, y0 + borderPx, accentCol);
        DrawSolidRect(dev, x0, y1 - borderPx * 0.65f, x1, y1, (accentCol & 0x00FFFFFFu) | 0x88000000u);
        DrawSolidRect(dev, x0, y0, x0 + borderPx * 1.6f, y1, accentCol);
    }

    float MeasureTextWidth(const char* text, float scale) {
        if (!text) return 0.0f;
        float w = 0.0f;
        for (const char* p = text; *p; ++p) {
            unsigned char c = static_cast<unsigned char>(*p);
            if (c < kFirstChar || c > kLastChar) c = ' ';
            w += g_glyphs[c - kFirstChar].advancePx * scale;
        }
        return w;
    }

    void DrawTextLine(IDirect3DDevice9* dev, const char* text, float x, float y, float scale, DWORD color, bool shadow = true) {
        if (!text || !*text || !g_fontAtlasTex) return;

        dev->SetTexture(0, g_fontAtlasTex);
        dev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
        dev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
        dev->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
        dev->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
        dev->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
        dev->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
        dev->SetFVF(D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1);

        UITextVertex verts[192 * 6];
        auto emitPass = [&](float ox, float oy, DWORD passCol) {
            int vc = 0;
            float cx = x + ox;
            float cy = y + oy;
            for (const char* p = text; *p && vc + 6 <= 192 * 6; ++p) {
                unsigned char c = static_cast<unsigned char>(*p);
                if (c < kFirstChar || c > kLastChar) c = ' ';
                const GlyphMetric& gm = g_glyphs[c - kFirstChar];
                float gw = gm.widthPx * scale;
                float gh = gm.heightPx * scale;
                if (c != ' ') {
                    float x0 = cx - 0.5f, y0 = cy - 0.5f;
                    float x1 = x0 + gw,   y1 = y0 + gh;
                    verts[vc++] = { x0, y0, 0.0f, 1.0f, passCol, gm.u0, gm.v0 };
                    verts[vc++] = { x1, y0, 0.0f, 1.0f, passCol, gm.u1, gm.v0 };
                    verts[vc++] = { x0, y1, 0.0f, 1.0f, passCol, gm.u0, gm.v1 };
                    verts[vc++] = { x1, y0, 0.0f, 1.0f, passCol, gm.u1, gm.v0 };
                    verts[vc++] = { x1, y1, 0.0f, 1.0f, passCol, gm.u1, gm.v1 };
                    verts[vc++] = { x0, y1, 0.0f, 1.0f, passCol, gm.u0, gm.v1 };
                }
                cx += gm.advancePx * scale;
            }
            if (vc >= 6) {
                dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST, vc / 3, verts, sizeof(UITextVertex));
            }
        };

        if (shadow) {
            DWORD shadowAlpha = ((color >> 24) * 200u / 255u) << 24;
            emitPass(1.5f * scale, 1.5f * scale, shadowAlpha | 0x000000u);
        }
        emitPass(0.0f, 0.0f, color);
    }

    void RenderPursuitHudForViewport(IDirect3DDevice9* dev, int playerIdx, float W, float halfBottomY, float uiScale) {
        const auto& hs    = Gameplay::PursuitCoordinator::GetPlayerHudState(playerIdx);
        const auto& other = Gameplay::PursuitCoordinator::GetPlayerHudState(1 - playerIdx);
        if (!hs.inPursuit && !other.inPursuit) return;

        const bool evadedPartner = (!hs.inPursuit && other.inPursuit);
        const bool flashFast     = ((GetTickCount() / 160u) & 1u) != 0;
        const float panelW       = (evadedPartner ? 332.0f : 292.0f) * uiScale;
        const float panelH       = 40.0f * uiScale;
        const float x0           = (W - panelW) * 0.5f;
        const float y1           = halfBottomY - 10.0f * uiScale;
        const float y0           = y1 - panelH;

        constexpr DWORD kColEvadedGreen = 0xFF42E868u;
        DWORD borderCol = evadedPartner ? kColEvadedGreen : (hs.inCooldown ? kColBluePolice : (hs.bustMeter01 > 0.50f && flashFast ? kColRedAlert : kColGold));
        DrawBorderedPanel(dev, x0, y0, x0 + panelW, y1, kColBgDark, borderCol, 2.0f * uiScale);

        char header[96] = {};
        if (evadedPartner) {
            std::snprintf(header, sizeof(header), "P%d EVADED! FREE ROAM - WAIT FOR P%d", playerIdx + 1, (2 - playerIdx));
        } else if (hs.isBusted) {
            std::snprintf(header, sizeof(header), "P%d  BUSTED!", playerIdx + 1);
        } else if (hs.inCooldown) {
            std::snprintf(header, sizeof(header), "P%d  COOLDOWN   HEAT x%d", playerIdx + 1, hs.heatLevel);
        } else {
            std::snprintf(header, sizeof(header), "P%d  PURSUIT   HEAT x%d   COPS: %d", playerIdx + 1, hs.heatLevel, hs.copsChasing);
        }
        float txtScale = 0.72f * uiScale;
        float tw = MeasureTextWidth(header, txtScale);
        DrawTextLine(dev, header, x0 + (panelW - tw) * 0.5f, y0 + 4.0f * uiScale, txtScale,
                     evadedPartner ? kColEvadedGreen : (hs.isBusted ? kColRedAlert : kColGoldBright));

        const float barY0 = y0 + 23.0f * uiScale;
        const float barY1 = y1 - 6.0f * uiScale;
        if (evadedPartner) {
            static constexpr const char* kLockMsg = "GARAGES LOCKED UNTIL BOTH PLAYERS EVADE";
            const float lScale = 0.54f * uiScale;
            const float lw = MeasureTextWidth(kLockMsg, lScale);
            DrawTextLine(dev, kLockMsg, x0 + (panelW - lw) * 0.5f, barY0 - 1.0f * uiScale, lScale, 0xFFB8F6C8u);
        } else {
            // Dual progress bars: Left = BUSTED meter, Right = EVADE / COOLDOWN meter
            const float padX  = 10.0f * uiScale;
            const float midGap = 10.0f * uiScale;
            const float barW  = (panelW - padX * 2.0f - midGap) * 0.5f;

            // Bust bar (left)
            float bx0 = x0 + padX;
            DrawSolidRect(dev, bx0, barY0, bx0 + barW, barY1, kColBarTrack);
            if (hs.bustMeter01 > 0.01f) {
                DWORD bCol = (hs.bustMeter01 > 0.6f && !flashFast) ? 0xFFFF7040u : kColRedAlert;
                DrawSolidRect(dev, bx0, barY0, bx0 + barW * hs.bustMeter01, barY1, bCol);
            }

            // Evade / Cooldown bar (right)
            float ex0 = bx0 + barW + midGap;
            DrawSolidRect(dev, ex0, barY0, ex0 + barW, barY1, kColBarTrack);
            if (hs.evadeMeter01 > 0.01f) {
                DWORD eCol = hs.inCooldown ? kColBluePolice : kColGold;
                DrawSolidRect(dev, ex0, barY0, ex0 + barW * hs.evadeMeter01, barY1, eCol);
            }
        }

        // Urgent Partner Rescue Alert when SharedTeamBust is endangered by partner getting pinned!
        if (other.inPursuit && !other.isBusted && other.bustMeter01 >= 0.52f && flashFast) {
            char rescue[80] = {};
            std::snprintf(rescue, sizeof(rescue), "! HELP PLAYER %d - ALMOST BUSTED (%d%%) !",
                          (2 - playerIdx), static_cast<int>(other.bustMeter01 * 100.0f));
            float rScale = 0.76f * uiScale;
            float rw     = MeasureTextWidth(rescue, rScale);
            float ry1    = y0 - 4.0f * uiScale;
            float ry0    = ry1 - 22.0f * uiScale;
            DrawBorderedPanel(dev, (W - rw) * 0.5f - 10.0f * uiScale, ry0, (W + rw) * 0.5f + 10.0f * uiScale, ry1, 0xD82A0808u, kColRedAlert, 2.0f * uiScale);
            DrawTextLine(dev, rescue, (W - rw) * 0.5f, ry0 + 2.0f * uiScale, rScale, 0xFFFFD8D8u);
        }
    }

    void FormatKeyHint(int vk, char* out, size_t cap, const char* fallback) {
        if (vk > 0) {
            Input::InputRouter::FormatVirtualKeyName(vk, out, cap);
            if (out[0] && out[0] != '-') return;
        }
        strncpy_s(out, cap, fallback, _TRUNCATE);
    }

    void RenderSplitCarSelectOverlay(IDirect3DDevice9* dev, float W, float H, float uiScale) {
        if (!Garage::SplitCarSelect::IsActive() || Garage::SplitCarSelect::IsInSubDialog()) return;

        constexpr DWORD kColReadyGreen = 0xFF42E868u;
        const bool isCarLot = Garage::SplitCarSelect::IsCarLotMode();
        const bool ready[2] = {
            Garage::SplitCarSelect::IsPlayerReady(0),
            Garage::SplitCarSelect::IsPlayerReady(1)
        };

        for (int pl = 0; pl < 2; ++pl) {
            const auto& ctx    = Player::PlayerContext::Get(pl);
            const float topY   = (pl == 0 ? 8.0f * uiScale : H * 0.5f + 8.0f * uiScale);
            const bool isReady = !isCarLot && ready[pl];
            const DWORD accent = isReady ? kColReadyGreen : (pl == 0 ? kColGold : kColBluePolice);

            char badge[140] = {};
            if (isCarLot) {
                std::snprintf(
                    badge, sizeof(badge),
                    "PLAYER %d  -  CAR LOT   |   $%d",
                    pl + 1, ctx.Cash());
            } else {
                std::snprintf(
                    badge, sizeof(badge),
                    "PLAYER %d   |   $%d   |   %s",
                    pl + 1, ctx.Cash(), isReady ? "READY" : "SELECTING");
            }

            const float bScale = 0.74f * uiScale;
            const float bw     = MeasureTextWidth(badge, bScale);
            const float padX   = 14.0f * uiScale;
            const float bx0    = (W - bw) * 0.5f - padX;
            const float bx1    = (W + bw) * 0.5f + padX;
            const float by1    = topY + 25.0f * uiScale;

            DrawBorderedPanel(dev, bx0, topY, bx1, by1, kColBgHeader, accent, 2.0f * uiScale);
            DrawTextLine(dev, badge, (W - bw) * 0.5f, topY + 4.0f * uiScale, bScale, isReady ? kColReadyGreen : kColGoldBright);

            char kLeft[24] = {}, kRight[24] = {}, kAcc[24] = {}, kHint[160] = {};
            if (pl == 0) {
                int lVk = Input::InputRouter::GetPlayerActionVk(0, 2, 0);
                int rVk = Input::InputRouter::GetPlayerActionVk(0, 3, 0);
                FormatKeyHint(lVk > 0 ? lVk : VK_LEFT,  kLeft,  sizeof(kLeft),  "LEFT");
                FormatKeyHint(rVk > 0 ? rVk : VK_RIGHT, kRight, sizeof(kRight), "RIGHT");
                if (isCarLot) {
                    std::snprintf(kHint, sizeof(kHint), "[%s / %s] BROWSE   [ENTER / PAD A] BUY CAR   [ESC] EXIT", kLeft, kRight);
                } else {
                    std::snprintf(
                        kHint, sizeof(kHint),
                        isReady ? "[%s] / [ESC] UNLOCK" : "[%s / %s] BROWSE   [ENTER] READY",
                        isReady ? "ESC" : kLeft, kRight);
                }
            } else {
                FormatKeyHint(Input::InputRouter::GetPlayerActionVk(1, 2, 0), kLeft,  sizeof(kLeft),  "A");
                FormatKeyHint(Input::InputRouter::GetPlayerActionVk(1, 3, 0), kRight, sizeof(kRight), "D");
                int accVk = Input::InputRouter::GetPlayerActionVk(1, 0, 0);
                if (accVk <= 0) accVk = Input::InputRouter::GetPlayerActionVk(1, 4, 0);
                FormatKeyHint(accVk, kAcc, sizeof(kAcc), "W");
                if (isCarLot) {
                    std::snprintf(kHint, sizeof(kHint), "[%s / %s] BROWSE   [%s / PAD A] BUY CAR", kLeft, kRight, kAcc);
                } else {
                    std::snprintf(
                        kHint, sizeof(kHint),
                        isReady ? "[BRAKE / PAD B] UNLOCK" : "[%s / %s] BROWSE   [%s / PAD A] READY",
                        kLeft, kRight, kAcc);
                }
            }

            const float hScale = 0.58f * uiScale;
            const float hw     = MeasureTextWidth(kHint, hScale);
            const float hy0    = by1 + 3.0f * uiScale;
            const float hy1    = hy0 + 18.0f * uiScale;
            DrawSolidRect(dev, (W - hw) * 0.5f - 8.0f * uiScale, hy0, (W + hw) * 0.5f + 8.0f * uiScale, hy1, 0xB80B0D10u);
            DrawTextLine(dev, kHint, (W - hw) * 0.5f, hy0 + 2.5f * uiScale, hScale, kColSteel);
        }

        if (!isCarLot && ready[0] != ready[1]) {
            const char* waitTxt = ready[0]
                ? "PLAYER 1 READY  -  WAITING FOR PLAYER 2"
                : "PLAYER 2 READY  -  WAITING FOR PLAYER 1";
            const float wScale = 0.68f * uiScale;
            const float ww     = MeasureTextWidth(waitTxt, wScale);
            const float wy0    = H * 0.5f - 11.0f * uiScale;
            const float wy1    = H * 0.5f + 11.0f * uiScale;
            DrawBorderedPanel(dev, (W - ww) * 0.5f - 12.0f * uiScale, wy0, (W + ww) * 0.5f + 12.0f * uiScale, wy1, kColBgHeader, kColReadyGreen, 1.8f * uiScale);
            DrawTextLine(dev, waitTxt, (W - ww) * 0.5f, wy0 + 3.0f * uiScale, wScale, kColReadyGreen);
        }
    }

    void RenderSplitCustomizeOverlay(IDirect3DDevice9* dev, float W, float H, float uiScale) {
        if (!Garage::SplitCustomizeShop::IsActive() || Garage::SplitCustomizeShop::IsInSubDialog()) return;

        constexpr DWORD kColActiveGreen = 0xFF42E868u;
        const DWORD now = GetTickCount();
        const auto& panel0 = Garage::SplitCustomizeShop::GetPlayerPanel(0);
        const auto& panel1 = Garage::SplitCustomizeShop::GetPlayerPanel(1);

        for (int pl = 0; pl < 2; ++pl) {
            const auto& p      = Garage::SplitCustomizeShop::GetPlayerPanel(pl);
            const float halfY0 = (pl == 0) ? 0.0f : (H * 0.5f);
            const float halfY1 = (pl == 0) ? (H * 0.5f) : H;
            const float topY   = halfY0 + 8.0f * uiScale;
            const DWORD accent = p.exitReady ? kColActiveGreen : (pl == 0 ? kColGold : kColBluePolice);

            // 1. Top compact header bar
            char badge[140] = {};
            if (p.exitReady) {
                std::snprintf(badge, sizeof(badge), "PLAYER %d  |  CUSTOMIZE SHOP  |  $%d  |  READY TO EXIT", pl + 1, p.cash);
            } else {
                std::snprintf(badge, sizeof(badge), "PLAYER %d  |  CUSTOMIZE SHOP  |  $%d", pl + 1, p.cash);
            }
            const float bScale = 0.70f * uiScale;
            const float bw     = MeasureTextWidth(badge, bScale);
            const float bx0    = (W - bw) * 0.5f - 14.0f * uiScale;
            const float bx1    = (W + bw) * 0.5f + 14.0f * uiScale;
            const float by1    = topY + 23.0f * uiScale;
            DrawBorderedPanel(dev, bx0, topY, bx1, by1, kColBgHeader, accent, 2.0f * uiScale);
            DrawTextLine(dev, badge, (W - bw) * 0.5f, topY + 3.5f * uiScale, bScale, p.exitReady ? kColActiveGreen : kColGoldBright);

            // 2. Left semi-transparent menu panel (~36% screen width so 64% right side shows the 3D car!)
            const float menuX0 = 16.0f * uiScale;
            const float menuW  = W * 0.36f;
            const float menuY0 = by1 + 6.0f * uiScale;
            const float menuY1 = halfY1 - 28.0f * uiScale;
            const float menuH  = menuY1 - menuY0;
            if (menuH > 60.0f * uiScale) {
                DrawBorderedPanel(dev, menuX0, menuY0, menuX0 + menuW, menuY1, 0xCC0A0D12u, accent, 1.8f * uiScale);

                const char* crumb = "MAIN MENU";
                char crumbBuf[96] = {};
                if (p.depth == Garage::CustomizeMenuDepth::SubCategory) {
                    static constexpr const char* kMainNames[4] = { "PERFORMANCE", "PARTS", "VISUALS", "EXIT" };
                    std::snprintf(crumbBuf, sizeof(crumbBuf), "%s  >  SELECT CATEGORY",
                                  kMainNames[p.mainCursor >= 0 && p.mainCursor < 4 ? p.mainCursor : 0]);
                    crumb = crumbBuf;
                } else if (p.depth == Garage::CustomizeMenuDepth::ItemBrowser) {
                    const auto cat = static_cast<Garage::CustomizeMainCat>(p.mainCursor);
                    const char* subNm = Garage::SplitCustomizeShop::GetSubCategoryName(cat, p.subCursor);
                    std::snprintf(crumbBuf, sizeof(crumbBuf), "%s (%d/%d)",
                                  subNm ? subNm : "ITEMS",
                                  p.itemCount > 0 ? (p.itemCursor + 1) : 0, p.itemCount);
                    crumb = crumbBuf;
                }
                const float cScale = 0.62f * uiScale;
                DrawTextLine(dev, crumb, menuX0 + 10.0f * uiScale, menuY0 + 6.0f * uiScale, cScale, accent);
                DrawSolidRect(dev, menuX0 + 8.0f * uiScale, menuY0 + 23.0f * uiScale, menuX0 + menuW - 8.0f * uiScale, menuY0 + 24.5f * uiScale, 0x60FFFFFFu);

                const float listTop = menuY0 + 28.0f * uiScale;
                const float rowH    = 20.0f * uiScale;
                const float rScale  = 0.58f * uiScale;

                if (p.depth == Garage::CustomizeMenuDepth::MainCategory) {
                    static constexpr const char* kMainItems[4] = {
                        "PERFORMANCE", "PARTS", "VISUALS", "DONE / EXIT SHOP"
                    };
                    for (int i = 0; i < 4; ++i) {
                        const float ry0 = listTop + i * rowH;
                        const bool sel  = (p.mainCursor == i);
                        if (sel) {
                            DrawSolidRect(dev, menuX0 + 6.0f * uiScale, ry0, menuX0 + menuW - 6.0f * uiScale, ry0 + rowH - 2.0f * uiScale, 0x55FFB830u);
                        }
                        DWORD txtCol = sel ? kColGoldBright : 0xFFE6ECF2u;
                        if (i == 3 && p.exitReady) txtCol = kColActiveGreen;
                        DrawTextLine(dev, kMainItems[i], menuX0 + 12.0f * uiScale, ry0 + 2.5f * uiScale, rScale, txtCol);
                    }
                } else if (p.depth == Garage::CustomizeMenuDepth::SubCategory) {
                    const auto cat = static_cast<Garage::CustomizeMainCat>(p.mainCursor);
                    const int cnt  = Garage::SplitCustomizeShop::GetSubCategoryCount(cat);
                    constexpr int kMaxVis = 7;
                    int startIdx = (p.subCursor >= kMaxVis) ? (p.subCursor - kMaxVis + 1) : 0;
                    for (int row = 0; row < kMaxVis && (startIdx + row) < cnt; ++row) {
                        const int idx = startIdx + row;
                        const float ry0 = listTop + row * rowH;
                        const bool sel  = (p.subCursor == idx);
                        if (sel) {
                            DrawSolidRect(dev, menuX0 + 6.0f * uiScale, ry0, menuX0 + menuW - 6.0f * uiScale, ry0 + rowH - 2.0f * uiScale, 0x55FFB830u);
                        }
                        const char* nm = Garage::SplitCustomizeShop::GetSubCategoryName(cat, idx);
                        DrawTextLine(dev, nm ? nm : "", menuX0 + 12.0f * uiScale, ry0 + 2.5f * uiScale, rScale, sel ? kColGoldBright : 0xFFE6ECF2u);
                    }
                } else {
                    const int cnt = p.itemCount;
                    constexpr int kMaxVis = 7;
                    int startIdx = 0;
                    if (cnt > kMaxVis) {
                        startIdx = p.itemCursor - (kMaxVis / 2);
                        if (startIdx < 0) startIdx = 0;
                        if (startIdx + kMaxVis > cnt) startIdx = cnt - kMaxVis;
                    }
                    for (int row = 0; row < kMaxVis && (startIdx + row) < cnt; ++row) {
                        const int idx   = startIdx + row;
                        const auto& it  = p.items[idx];
                        const float ry0 = listTop + row * rowH;
                        if (ry0 + rowH > menuY1 - 24.0f * uiScale) break;
                        const bool sel  = (p.itemCursor == idx);
                        if (sel) {
                            DrawSolidRect(dev, menuX0 + 6.0f * uiScale, ry0, menuX0 + menuW - 6.0f * uiScale, ry0 + rowH - 2.0f * uiScale, 0x55FFB830u);
                        }

                        char rightTxt[24] = {};
                        if (it.installed) {
                            std::snprintf(rightTxt, sizeof(rightTxt), "[INSTALLED]");
                        } else if (it.price == 0) {
                            std::snprintf(rightTxt, sizeof(rightTxt), "FREE");
                        } else {
                            std::snprintf(rightTxt, sizeof(rightTxt), "$%d", it.price);
                        }
                        const float rw = MeasureTextWidth(rightTxt, rScale);
                        const DWORD rightCol = it.installed ? kColActiveGreen : (p.cash < it.price ? kColRedAlert : kColGoldBright);
                        DrawTextLine(dev, rightTxt, menuX0 + menuW - 10.0f * uiScale - rw, ry0 + 2.5f * uiScale, rScale, rightCol);
                        DrawTextLine(dev, it.label, menuX0 + 12.0f * uiScale, ry0 + 2.5f * uiScale, rScale, sel ? 0xFFFFFFFFu : 0xFFD8E0E8u);
                    }

                    // Live Performance tier indicator bar
                    if (p.isPerformance && p.itemCursor >= 0 && p.itemCursor < p.itemCount) {
                        const float tierY0 = menuY1 - 24.0f * uiScale;
                        const float tierY1 = menuY1 - 15.0f * uiScale;
                        const float barW   = (menuW - 24.0f * uiScale) * 0.25f;
                        const int lvl      = p.items[p.itemCursor].perfLevel;
                        for (int b = 0; b < 4; ++b) {
                            const float bx = menuX0 + 12.0f * uiScale + b * (barW + 2.0f * uiScale);
                            DrawSolidRect(dev, bx, tierY0, bx + barW - 2.0f * uiScale, tierY1, kColBarTrack);
                            if (b < lvl) {
                                DrawSolidRect(dev, bx, tierY0, bx + barW - 2.0f * uiScale, tierY1, (lvl >= 4) ? kColActiveGreen : accent);
                            }
                        }
                    }
                }

                // Transient status feedback inside bottom of panel
                if (p.statusUntilMs != 0 && static_cast<int32_t>(p.statusUntilMs - now) > 0 && p.statusMsg[0] != '\0') {
                    const float sScale = 0.56f * uiScale;
                    DrawTextLine(dev, p.statusMsg, menuX0 + 10.0f * uiScale, menuY1 - 15.0f * uiScale, sScale, kColActiveGreen);
                }
            }

            // 3. Bottom compact control hint bar for that player
            const char* hint = (pl == 0)
                ? "P1: ARROWS NAV  |  ENTER/SPACE BUY/SELECT  |  ESC/BACK RETURN/EXIT"
                : "P2: W/S/A/D (NUM) NAV  |  F/Y/PAD A BUY/SELECT  |  Q/E/PAD B RETURN/EXIT";
            const float hScale = 0.54f * uiScale;
            const float hw     = MeasureTextWidth(hint, hScale);
            const float hy0    = halfY1 - 22.0f * uiScale;
            const float hy1    = halfY1 - 4.0f * uiScale;
            DrawSolidRect(dev, (W - hw) * 0.5f - 8.0f * uiScale, hy0, (W + hw) * 0.5f + 8.0f * uiScale, hy1, 0xC80B0D10u);
            DrawTextLine(dev, hint, (W - hw) * 0.5f, hy0 + 2.5f * uiScale, hScale, kColSteel);
        }

        if (panel0.exitReady != panel1.exitReady) {
            const char* waitTxt = panel0.exitReady
                ? "PLAYER 1 READY TO EXIT  -  WAITING FOR PLAYER 2"
                : "PLAYER 2 READY TO EXIT  -  WAITING FOR PLAYER 1";
            const float wScale = 0.68f * uiScale;
            const float ww     = MeasureTextWidth(waitTxt, wScale);
            const float wy0    = H * 0.5f - 11.0f * uiScale;
            const float wy1    = H * 0.5f + 11.0f * uiScale;
            DrawBorderedPanel(dev, (W - ww) * 0.5f - 12.0f * uiScale, wy0, (W + ww) * 0.5f + 12.0f * uiScale, wy1, kColBgHeader, kColActiveGreen, 1.8f * uiScale);
            DrawTextLine(dev, waitTxt, (W - ww) * 0.5f, wy0 + 3.0f * uiScale, wScale, kColActiveGreen);
        }
    }

    void RenderFreeRoamTriggerPrompt(IDirect3DDevice9* dev, float W, float H, float uiScale) {
        const auto& st = World::CareerManager::GetFreeRoamTriggerState();
        if (st.kind == World::FreeRoamTriggerKind::None) return;

        const char* title = "ROCKPORT LOCATION";
        switch (st.kind) {
            case World::FreeRoamTriggerKind::SafeHouse:  title = "ENTER SAFE HOUSE"; break;
            case World::FreeRoamTriggerKind::CarLot:     title = "ENTER CAR LOT (SPLIT-SCREEN)"; break;
            case World::FreeRoamTriggerKind::CustomShop: title = "ENTER ONE-STOP CUSTOMIZE SHOP"; break;
            case World::FreeRoamTriggerKind::RaceEvent:  title = "ENTER CAREER EVENT"; break;
            default: break;
        }

        const bool bothIn = st.playerInside[0] && st.playerInside[1];
        constexpr DWORD kColReadyGreen = 0xFF42E868u;
        const DWORD borderCol = bothIn ? kColReadyGreen : kColGold;

        for (int pl = 0; pl < 2; ++pl) {
            const float baseCenterY = (pl == 0) ? (H * 0.34f) : (H * 0.84f);
            char statusLine[160] = {};
            if (bothIn) {
                std::snprintf(
                    statusLine, sizeof(statusLine),
                    "BOTH CARS HERE  |  PRESS %s TO ENTER",
                    (pl == 0) ? "[ENTER / PAD A]" : "[Y / F / PAD A]");
            } else {
                std::snprintf(
                    statusLine, sizeof(statusLine),
                    "P1: %s   P2: %s   |   %s",
                    st.playerAgreed[0] ? "AGREED!" : (st.playerInside[0] ? "AT MARKER" : "FAR"),
                    st.playerAgreed[1] ? "AGREED!" : (st.playerInside[1] ? "AT MARKER" : "FAR"),
                    (pl == 0) ? "[ENTER / PAD A] AGREE" : "[Y / F / PAD A] AGREE");
            }

            const float tScale = 0.72f * uiScale;
            const float sScale = 0.58f * uiScale;
            const float tw     = MeasureTextWidth(title, tScale);
            const float sw     = MeasureTextWidth(statusLine, sScale);
            const float boxW   = (tw > sw ? tw : sw) + 28.0f * uiScale;
            const float x0     = (W - boxW) * 0.5f;
            const float x1     = (W + boxW) * 0.5f;
            const float y0     = baseCenterY - 24.0f * uiScale;
            const float y1     = baseCenterY + 22.0f * uiScale;

            DrawBorderedPanel(dev, x0, y0, x1, y1, 0xE20B0E12u, borderCol, 2.0f * uiScale);
            DrawTextLine(dev, title,      (W - tw) * 0.5f, y0 + 5.0f * uiScale,  tScale, bothIn ? kColReadyGreen : kColGoldBright);
            DrawTextLine(dev, statusLine, (W - sw) * 0.5f, y0 + 25.0f * uiScale, sScale, 0xFFEAEFF4u);
        }
    }

    void RenderTimedBannerAndNotices(IDirect3DDevice9* dev, float W, float H, float uiScale, bool splitActive) {
        DWORD now = GetTickCount();
        bool hasBanner = (g_bannerUntilMs != 0 && static_cast<int>(g_bannerUntilMs - now) > 0 && g_bannerText[0] != '\0');

        if (hasBanner) {
            float tScale = 0.88f * uiScale;
            float tw     = MeasureTextWidth(g_bannerText, tScale);
            float padX   = 18.0f * uiScale;
            float x0     = (W - tw) * 0.5f - padX;
            float x1     = (W + tw) * 0.5f + padX;
            float cy     = splitActive ? (H * 0.5f) : (48.0f * uiScale);
            float y0     = cy - 16.0f * uiScale;
            float y1     = cy + 16.0f * uiScale;

            bool isBustBanner = Gameplay::PursuitCoordinator::IsTeamBustedBannerActive();
            DrawBorderedPanel(dev, x0, y0, x1, y1, kColBgHeader, isBustBanner ? kColRedAlert : kColGold, 2.5f * uiScale);
            DrawTextLine(dev, g_bannerText, (W - tw) * 0.5f, y0 + 5.5f * uiScale, tScale, isBustBanner ? 0xFFFFD0D0u : kColGoldBright);
            return;
        }

        if (splitActive && World::CareerManager::IsSeparationNoticeActive()) {
            char sep[112] = {};
            std::snprintf(
                sep, sizeof(sep),
                "CO-OP DISTANCE: %.0fm  |  HOLD [F8] IN FREE ROAM TO REGROUP",
                World::CareerManager::CurrentPlayerSeparationMeters());
            float tScale = 0.70f * uiScale;
            float tw     = MeasureTextWidth(sep, tScale);
            float x0     = (W - tw) * 0.5f - 12.0f * uiScale;
            float x1     = (W + tw) * 0.5f + 12.0f * uiScale;
            float y0     = H * 0.5f - 12.0f * uiScale;
            float y1     = H * 0.5f + 12.0f * uiScale;
            DrawBorderedPanel(dev, x0, y0, x1, y1, kColBgDark, kColSteel, 1.8f * uiScale);
            DrawTextLine(dev, sep, (W - tw) * 0.5f, y0 + 3.5f * uiScale, tScale, kColSteel);
        }
    }

    void RenderGamepadVectorIcon(IDirect3DDevice9* dev, float cx, float cy, float size, DWORD accentCol, float alpha) {
        const DWORD bodyCol   = ScaleAlpha(0xFF282E38u, alpha);
        const DWORD trimCol   = ScaleAlpha(0xFF4C5564u, alpha);
        const DWORD lightCol  = ScaleAlpha(accentCol, alpha);
        const DWORD padCol    = ScaleAlpha(0xFFE6ECF4u, alpha);

        const float hw = size * 0.50f;
        const float hh = size * 0.30f;

        // Left & right ergonomic grips
        DrawSolidRect(dev, cx - hw, cy - hh * 0.55f, cx - hw * 0.42f, cy + hh * 1.15f, trimCol);
        DrawSolidRect(dev, cx + hw * 0.42f, cy - hh * 0.55f, cx + hw, cy + hh * 1.15f, trimCol);
        DrawSolidRect(dev, cx - hw * 0.92f, cy - hh * 0.48f, cx - hw * 0.46f, cy + hh * 1.05f, bodyCol);
        DrawSolidRect(dev, cx + hw * 0.46f, cy - hh * 0.48f, cx + hw * 0.92f, cy + hh * 1.05f, bodyCol);

        // Central bridge + PS5 DualSense top lightbar accent
        DrawSolidRect(dev, cx - hw * 0.72f, cy - hh, cx + hw * 0.72f, cy + hh * 0.58f, trimCol);
        DrawSolidRect(dev, cx - hw * 0.66f, cy - hh * 0.85f, cx + hw * 0.66f, cy + hh * 0.48f, bodyCol);
        DrawSolidRect(dev, cx - hw * 0.36f, cy - hh * 0.96f, cx + hw * 0.36f, cy - hh * 0.68f, lightCol);

        // Minimalist D-pad cross (left) & face button dots (right)
        const float dCx = cx - hw * 0.42f;
        const float dCy = cy - hh * 0.10f;
        const float dA  = size * 0.08f;
        const float dT  = size * 0.025f;
        DrawSolidRect(dev, dCx - dA, dCy - dT, dCx + dA, dCy + dT, padCol);
        DrawSolidRect(dev, dCx - dT, dCy - dA, dCx + dT, dCy + dA, padCol);

        const float bCx = cx + hw * 0.42f;
        const float bR  = size * 0.032f;
        DrawSolidRect(dev, bCx - bR * 2.2f, dCy - bR, bCx - bR * 0.4f, dCy + bR, lightCol);
        DrawSolidRect(dev, bCx + bR * 0.4f, dCy - bR, bCx + bR * 2.2f, dCy + bR, padCol);
    }

    void RenderControllerToasts(IDirect3DDevice9* dev, float W, float uiScale) {
        const DWORD now = GetTickCount();
        AdvanceToastQueue(now);
        if (g_toastCount <= 0) return;

        const ControllerToast& t = g_toasts[0];
        const DWORD elapsed = now - t.startMs;

        constexpr float kSlideInMs  = 240.0f;
        constexpr float kSlideOutMs = 280.0f;

        float slide01 = 1.0f;
        float alpha   = 1.0f;
        if (static_cast<float>(elapsed) < kSlideInMs) {
            const float u = Clamp01(static_cast<float>(elapsed) / kSlideInMs);
            const float inv = 1.0f - u;
            slide01 = 1.0f - inv * inv * inv; // cubic ease-out
            alpha   = u;
        } else if (elapsed + static_cast<DWORD>(kSlideOutMs) > t.durationMs) {
            const float rem = Clamp01(static_cast<float>(t.durationMs - elapsed) / kSlideOutMs);
            slide01 = rem * rem;
            alpha   = rem;
        }

        const float margin = 18.0f * uiScale;
        const float cardW  = 334.0f * uiScale;
        const float cardH  = 70.0f * uiScale;
        const float x1Full = W - margin;
        const float shiftX = (1.0f - slide01) * (cardW + margin + 16.0f * uiScale);
        const float x0     = (x1Full - cardW) + shiftX;
        const float x1     = x1Full + shiftX;
        const float y0     = 18.0f * uiScale;
        const float y1     = y0 + cardH;

        const DWORD bgCol     = ScaleAlpha(0xEA0D1016u, alpha);
        const DWORD accentCol = ScaleAlpha(t.accentArgb, alpha);
        DrawBorderedPanel(dev, x0, y0, x1, y1, bgCol, accentCol, 2.2f * uiScale);

        // PS5/Carbon left icon bay
        const float iconBoxW = 54.0f * uiScale;
        DrawSolidRect(dev, x0 + 3.0f * uiScale, y0 + 3.0f * uiScale, x0 + iconBoxW, y1 - 3.0f * uiScale, ScaleAlpha(0xCC161B24u, alpha));
        RenderGamepadVectorIcon(dev, x0 + iconBoxW * 0.52f, y0 + cardH * 0.50f, 34.0f * uiScale, t.accentArgb, alpha);

        const float tx = x0 + iconBoxW + 10.0f * uiScale;
        DrawTextLine(dev, t.title,      tx, y0 + 7.0f * uiScale,  0.64f * uiScale, ScaleAlpha(t.accentArgb, alpha));
        DrawTextLine(dev, t.deviceLine, tx, y0 + 25.0f * uiScale, 0.66f * uiScale, ScaleAlpha(0xFFF4F7FAu, alpha));
        DrawTextLine(dev, t.statusLine, tx, y0 + 44.0f * uiScale, 0.58f * uiScale, ScaleAlpha(t.connected ? kColSteel : 0xFFFFB0B0u, alpha));
    }

    struct ClipPt {
        float x, y;
    };

    int ClipPolyVertical(const ClipPt* in, int inCount, ClipPt* out, float edgeX, bool keepRight) {
        if (inCount <= 0) return 0;
        int outCount = 0;
        ClipPt prev = in[inCount - 1];
        bool prevIn = keepRight ? (prev.x >= edgeX) : (prev.x <= edgeX);
        for (int i = 0; i < inCount; ++i) {
            const ClipPt cur = in[i];
            const bool curIn = keepRight ? (cur.x >= edgeX) : (cur.x <= edgeX);
            if (curIn != prevIn && std::fabs(cur.x - prev.x) > 1e-4f) {
                const float t = (edgeX - prev.x) / (cur.x - prev.x);
                out[outCount++] = { edgeX, prev.y + t * (cur.y - prev.y) };
            }
            if (curIn) {
                out[outCount++] = cur;
            }
            prev   = cur;
            prevIn = curIn;
        }
        return outCount;
    }

    void DrawDiagonalStripedRect(
        IDirect3DDevice9* dev,
        float x0, float y0, float x1, float y1,
        DWORD baseCol, DWORD stripeCol,
        float pitchPx, float stripeW) {
        DrawSolidRect(dev, x0, y0, x1, y1, baseCol);
        const float h = y1 - y0;
        if (x1 <= x0 || h <= 0.0f || pitchPx <= 1.0f || stripeW <= 0.5f) return;

        UIQuadVertex verts[256 * 3]{};
        int vc = 0;

        for (float bx = x0 - h - pitchPx; bx < x1 + pitchPx; bx += pitchPx) {
            const ClipPt raw[4] = {
                { bx + h,           y0 },
                { bx + h + stripeW, y0 },
                { bx + stripeW,     y1 },
                { bx,               y1 },
            };
            ClipPt tmp[8]{};
            ClipPt clipped[8]{};
            int n = ClipPolyVertical(raw, 4, tmp, x0, true);
            n     = ClipPolyVertical(tmp, n, clipped, x1, false);
            for (int i = 1; i + 1 < n; ++i) {
                if (vc + 3 > 256 * 3) {
                    dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST, vc / 3, verts, sizeof(UIQuadVertex));
                    vc = 0;
                }
                verts[vc++] = { clipped[0].x,     clipped[0].y,     0.0f, 1.0f, stripeCol };
                verts[vc++] = { clipped[i].x,     clipped[i].y,     0.0f, 1.0f, stripeCol };
                verts[vc++] = { clipped[i + 1].x, clipped[i + 1].y, 0.0f, 1.0f, stripeCol };
            }
        }
        if (vc >= 3) {
            dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST, vc / 3, verts, sizeof(UIQuadVertex));
        }
    }

    void DrawHollowKeycap(
        IDirect3DDevice9* dev,
        float x0, float y0, float x1, float y1,
        float borderPx, DWORD fillCol, DWORD frameCol) {
        const float inset = borderPx * 1.15f;
        DrawSolidRect(dev, x0 + inset, y0 + inset, x1 - inset, y1 - inset, fillCol);
        DrawSolidRect(dev, x0 + inset, y0, x1 - inset, y0 + borderPx, frameCol);
        DrawSolidRect(dev, x0 + inset, y1 - borderPx, x1 - inset, y1, frameCol);
        DrawSolidRect(dev, x0, y0 + inset, x0 + borderPx, y1 - inset, frameCol);
        DrawSolidRect(dev, x1 - borderPx, y0 + inset, x1, y1 - inset, frameCol);
    }

    // Matches EA Black Box's bottom action buttons ([Esc] Done / [1] Defaults / [2] Clear)
    float RenderNativeEAButton(
        IDirect3DDevice9* dev,
        float x0, float y0, float h, float screenW, float minBtnW,
        const char* keyTxt, const char* labelTxt) {
        const float bs      = h / 39.0f;
        const bool  singleK = (keyTxt && keyTxt[0] && !keyTxt[1]);
        const float kScale  = (singleK ? 0.88f : 0.72f) * bs;
        const float lScale  = 0.94f * bs;

        const float capPadL = screenW * 0.0065f;
        const float capPadY = h * 0.115f;
        const float capH    = h - 2.0f * capPadY;
        const float keyW    = MeasureTextWidth(keyTxt, kScale);
        const float minCapW = singleK ? (screenW * 0.0295f) : (screenW * 0.0445f);
        const float padCapW = keyW + (singleK ? (screenW * 0.010f) : (screenW * 0.012f));
        const float capW    = (padCapW > minCapW) ? padCapW : minCapW;
        const float capX0   = x0 + capPadL;
        const float capY0   = y0 + capPadY;

        const float stripGap  = screenW * 0.0055f;
        const float stripPadY = h * 0.10f;
        const float rightPad  = screenW * 0.0030f;
        const float stripX0   = capX0 + capW + stripGap;
        const float lblW      = MeasureTextWidth(labelTxt, lScale);
        const float fitX1     = stripX0 + lblW + screenW * 0.018f + rightPad;
        const float boxX1     = (fitX1 > x0 + minBtnW) ? fitX1 : (x0 + minBtnW);
        const float stripX1   = boxX1 - rightPad;

        DrawSolidRect(dev, x0, y0, boxX1, y0 + h, 0xEE020203u);
        DrawDiagonalStripedRect(
            dev,
            stripX0, y0 + stripPadY, stripX1, y0 + h - stripPadY,
            0xFF1F2124u, 0xFF070809u, h * 0.64f, h * 0.32f);
        DrawHollowKeycap(
            dev,
            capX0, capY0, capX0 + capW, capY0 + capH,
            h * 0.068f, 0xFF07080Au, 0xFFECEEF0u);

        const float keyTx = capX0 + (capW - keyW) * 0.5f;
        const float keyTy = capY0 + (capH - g_fontLineHeight * kScale) * 0.5f - 0.5f * bs;
        DrawTextLine(dev, keyTxt, keyTx, keyTy, kScale, 0xFFF4F6F8u, false);

        const float lblTx = stripX0 + screenW * 0.0065f;
        const float lblTy = y0 + (h - g_fontLineHeight * lScale) * 0.5f - 0.5f * bs;
        DrawTextLine(dev, labelTxt, lblTx, lblTy, lScale, 0xFFFFFFFFu, true);

        return boxX1 - x0;
    }

    void RenderControlsMenuOverlay(IDirect3DDevice9* dev, float W, float H, float uiScale) {
        const auto uiState = Input::InputRouter::GetControlsMenuState();
        if (!uiState.open) return;

        Input::ControllerSlotInfo slots[8]{};
        const int count = Input::InputRouter::GetControllerSlotsSnapshot(slots, 8);

        int connectedIdx[8]{};
        int connectedCount = 0;
        for (int i = 0; i < count; ++i) {
            if (slots[i].connected) {
                connectedIdx[connectedCount++] = i;
            }
        }

        // Top-right compact EA-styled live device radar
        const float panelW = 356.0f * uiScale;
        const float rowH   = 18.0f * uiScale;
        const float visRows = static_cast<float>(connectedCount > 0 ? (connectedCount > 4 ? 4 : connectedCount) : 1);
        const float panelH = (26.0f + visRows * 18.0f + 6.0f) * uiScale;
        const float px1    = W - 18.0f * uiScale;
        const float px0    = px1 - panelW;
        const float py0    = 12.0f * uiScale;
        const float py1    = py0 + panelH;

        DrawBorderedPanel(dev, px0, py0, px1, py1, 0xDC0D1014u, kColGold, 2.0f * uiScale);
        DrawSolidRect(dev, px0 + 3.0f * uiScale, py0 + 2.0f * uiScale, px1, py0 + 21.0f * uiScale, 0xCC1E1A12u);

        char hdr[64] = {};
        std::snprintf(hdr, sizeof(hdr), "DETECTED CONTROLLERS (%d)  |  HOT-PLUG LIVE", connectedCount);
        DrawTextLine(dev, hdr, px0 + 10.0f * uiScale, py0 + 4.0f * uiScale, 0.56f * uiScale, kColGoldBright);

        float ry = py0 + 24.0f * uiScale;
        if (connectedCount == 0) {
            DrawTextLine(dev, "No gamepad connected - plug USB/XInput anytime", px0 + 10.0f * uiScale, ry, 0.54f * uiScale, kColSteel);
        } else {
            const int showMax = connectedCount > 4 ? 4 : connectedCount;
            for (int k = 0; k < showMax; ++k) {
                const auto& s = slots[connectedIdx[k]];
                char slotLbl[32] = {};
                Input::InputRouter::FormatDeviceSlotLabel(s.deviceId, slotLbl, sizeof(slotLbl));

                char shortName[22] = {};
                strncpy_s(shortName, sizeof(shortName), s.deviceName[0] ? s.deviceName : "Controller", _TRUNCATE);

                char line[96] = {};
                std::snprintf(line, sizeof(line), "%s  -  %s", slotLbl, shortName);
                DrawTextLine(dev, line, px0 + 10.0f * uiScale, ry, 0.55f * uiScale, 0xFFEAEFF4u);

                const char* tag = "FREE";
                DWORD tagCol    = 0xFF42E868u;
                if (s.assignedPlayer == 0) { tag = "P1"; tagCol = kColGold; }
                else if (s.assignedPlayer == 1) { tag = "P2"; tagCol = kColBluePolice; }

                const float tagW = MeasureTextWidth(tag, 0.55f * uiScale);
                DrawTextLine(dev, tag, px1 - tagW - 10.0f * uiScale, ry, 0.55f * uiScale, tagCol);
                ry += rowH;
            }
        }

        // Bottom EA native button hints aligned seamlessly beside [Esc] Done [1] Defaults [2] Clear
        const float barY    = H * 0.9205f;
        const float barH    = H * 0.0508f;
        const float startX  = W * 0.6065f;
        const float gap     = W * 0.0080f;
        const float minBtnW = W * 0.158f;
        if (uiState.activeProfileTab >= 2) {
            char slotHint[48] = {};
            if (uiState.assignedDeviceId < 0) {
                std::snprintf(slotHint, sizeof(slotHint), "Slot (OFF)");
            } else if (uiState.assignedDeviceId <= 3) {
                std::snprintf(slotHint, sizeof(slotHint), "Slot (XInput %d)", uiState.assignedDeviceId);
            } else if (uiState.assignedDeviceId >= 10) {
                std::snprintf(slotHint, sizeof(slotHint), "Slot (USB %d)", uiState.assignedDeviceId - 10);
            } else {
                char slotLbl[32] = {};
                Input::InputRouter::FormatDeviceSlotLabel(uiState.assignedDeviceId, slotLbl, sizeof(slotLbl));
                std::snprintf(slotHint, sizeof(slotHint), "Slot (%s)", slotLbl);
            }

            const float w1 = RenderNativeEAButton(dev, startX, barY, barH, W, minBtnW, "3", slotHint);
            RenderNativeEAButton(dev, startX + w1 + gap, barY, barH, W, minBtnW, "4", "Detect Pad");
        } else {
            RenderNativeEAButton(dev, startX, barY, barH, W, W * 0.170f, "TAB", "Switch Player");
        }

        if (uiState.autoDetectActive) {
            const bool pulse = ((GetTickCount() / 220u) & 1u) != 0;
            char prompt[128] = {};
            std::snprintf(
                prompt, sizeof(prompt),
                "PRESS ANY BUTTON ON PLAYER %d CONTROLLER TO ASSIGN SLOT   ([ESC] CANCEL)",
                uiState.autoDetectPlayer + 1);
            const float pScale = 0.72f * uiScale;
            const float pw     = MeasureTextWidth(prompt, pScale);
            const float bx0    = (W - pw) * 0.5f - 18.0f * uiScale;
            const float bx1    = (W + pw) * 0.5f + 18.0f * uiScale;
            const float by0    = H * 0.842f;
            const float by1    = by0 + 28.0f * uiScale;
            DrawBorderedPanel(dev, bx0, by0, bx1, by1, 0xEE11151Cu, pulse ? kColGold : kColBluePolice, 2.2f * uiScale);
            DrawTextLine(dev, prompt, (W - pw) * 0.5f, by0 + 5.5f * uiScale, pScale, kColGoldBright);
        }
    }
} // namespace

void NativeUIManager::InstallLateHooks() {
    Render::SplitScreenRenderer::RegisterDeviceResetCallback(&NativeUIManager::OnDeviceReset);
    Core::Logger::Info("NativeUIManager initialized (authentic NFSMW D3D9 HUD & Co-op overlays ready).");
}

void NativeUIManager::OnDeviceReset() {
    if (g_uiStateBlock) {
        g_uiStateBlock->Release();
        g_uiStateBlock = nullptr;
    }
}

void NativeUIManager::Shutdown() {
    OnDeviceReset();
    if (g_fontAtlasTex) {
        g_fontAtlasTex->Release();
        g_fontAtlasTex = nullptr;
    }
    g_fontDevice = nullptr;
}

void NativeUIManager::ShowBannerNotice(const char* text, uint32_t durationMs) {
    if (!text || !*text) return;
    strncpy_s(g_bannerText, sizeof(g_bannerText), text, _TRUNCATE);
    g_bannerUntilMs = GetTickCount() + durationMs;
}

void NativeUIManager::PushControllerToast(
    const char* title,
    const char* deviceLine,
    const char* statusLine,
    uint32_t accentArgb,
    bool connected,
    uint32_t durationMs) {
    const DWORD now = GetTickCount();
    AdvanceToastQueue(now);
    if (g_toastCount >= kMaxToastQueue) {
        for (int i = 1; i < g_toastCount; ++i) {
            g_toasts[i - 1] = g_toasts[i];
        }
        --g_toastCount;
    }
    ControllerToast& slot = g_toasts[g_toastCount++];
    slot = {};
    strncpy_s(slot.title,      sizeof(slot.title),      title      ? title      : "", _TRUNCATE);
    strncpy_s(slot.deviceLine, sizeof(slot.deviceLine), deviceLine ? deviceLine : "", _TRUNCATE);
    strncpy_s(slot.statusLine, sizeof(slot.statusLine), statusLine ? statusLine : "", _TRUNCATE);
    slot.accentArgb = accentArgb ? accentArgb : kColGold;
    slot.connected  = connected;
    slot.durationMs = durationMs > 1200u ? durationMs : 1200u;
    if (g_toastCount == 1) {
        slot.active  = true;
        slot.startMs = now;
    }
}

void NativeUIManager::OnFrameRender() {
    if (!Core::ConfigurationManager::Get().enabled) return;
    if (World::CareerManager::IsMovieOrNisPlaying()) return;

    IDirect3DDevice9* dev = GetD3DDevice();
    if (!dev) return;

    const DWORD now           = GetTickCount();
    AdvanceToastQueue(now);
    const bool splitInGame    = Render::SplitScreenRenderer::IsSplitRenderingActive();
    const bool splitCarSelect = Garage::SplitCarSelect::IsActive() && !Garage::SplitCarSelect::IsInSubDialog();
    const bool splitCustomize = Garage::SplitCustomizeShop::IsActive() && !Garage::SplitCustomizeShop::IsInSubDialog();
    const bool hasTriggerCard = splitInGame && (World::CareerManager::GetFreeRoamTriggerState().kind != World::FreeRoamTriggerKind::None);
    const bool controlsOpen   = Input::InputRouter::IsControlsMenuOpen();
    const bool hasBanner      = (g_bannerUntilMs != 0 && static_cast<int>(g_bannerUntilMs - now) > 0);
    const bool hasToasts      = (g_toastCount > 0);
    if (!splitInGame && !splitCarSelect && !splitCustomize && !controlsOpen && !hasBanner && !hasToasts) return;

    if (!EnsureFontAtlas(dev)) return;

    IDirect3DSurface9* rt = nullptr;
    if (FAILED(dev->GetRenderTarget(0, &rt)) || !rt) return;
    D3DSURFACE_DESC desc{};
    rt->GetDesc(&desc);
    rt->Release();
    if (desc.Width == 0 || desc.Height == 0) return;

    if (!g_uiStateBlock) {
        dev->CreateStateBlock(D3DSBT_ALL, &g_uiStateBlock);
    }
    if (g_uiStateBlock) {
        g_uiStateBlock->Capture();
    }

    const float W = static_cast<float>(desc.Width);
    const float H = static_cast<float>(desc.Height);
    const float uiScale = (H / 720.0f) < 0.75f ? 0.75f : ((H / 720.0f) > 1.8f ? 1.8f : (H / 720.0f));

    D3DVIEWPORT9 vp = { 0, 0, desc.Width, desc.Height, 0.0f, 1.0f };
    dev->SetViewport(&vp);
    dev->SetVertexShader(nullptr);
    dev->SetPixelShader(nullptr);
    dev->SetRenderState(D3DRS_ZENABLE, FALSE);
    dev->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    dev->SetRenderState(D3DRS_ALPHABLENDENABLE, TRUE);
    dev->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA);
    dev->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA);
    dev->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
    dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
    dev->SetRenderState(D3DRS_STENCILENABLE, FALSE);
    dev->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
    dev->SetRenderState(D3DRS_FOGENABLE, FALSE);
    dev->SetRenderState(D3DRS_LIGHTING, FALSE);
    dev->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
    dev->SetTextureStageState(1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    dev->SetTextureStageState(1, D3DTSS_ALPHAOP, D3DTOP_DISABLE);
    dev->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
    dev->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
    dev->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
    dev->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
    dev->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
    dev->SetSamplerState(0, D3DSAMP_SRGBTEXTURE, FALSE);

    if (splitInGame) {
        RenderPursuitHudForViewport(dev, 0, W, H * 0.5f, uiScale);
        RenderPursuitHudForViewport(dev, 1, W, H,        uiScale);
        if (hasTriggerCard) {
            RenderFreeRoamTriggerPrompt(dev, W, H, uiScale);
        }
    }

    RenderControlsMenuOverlay(dev, W, H, uiScale);
    RenderSplitCarSelectOverlay(dev, W, H, uiScale);
    RenderSplitCustomizeOverlay(dev, W, H, uiScale);
    RenderTimedBannerAndNotices(dev, W, H, uiScale, splitInGame);
    RenderControllerToasts(dev, W, uiScale);

    if (g_uiStateBlock) {
        g_uiStateBlock->Apply();
    }
}

} // namespace Coop::UI
