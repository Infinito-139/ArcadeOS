#include "retro_host.h"
#include "../metadata/gamedb.h"
#include "../video/ui_draw.h"
#include "../video/ui_palette.h"
#include "../video/video_blit.h"

#include <circle/bcmframebuffer.h>
#include <circle/cputhrottle.h>
#include <circle/string.h>
#include <circle/synchronize.h>
#include <circle/usb/usbgamepad.h>
#include <stdarg.h>
#include <string.h>

static const char FromRetro[] = "RETRO";

static const unsigned MAX_CONVERT_W = 640;
static const unsigned MAX_CONVERT_H = 480;
static const unsigned OVERLAY_MAX_W = 520;
static const unsigned OVERLAY_MAX_H = 420;
static u16 s_OverlayBgBuf[OVERLAY_MAX_W * OVERLAY_MAX_H];
static u16 s_OverlayWorkBuf[OVERLAY_MAX_W * OVERLAY_MAX_H];
static u16 s_ConvertBuf[MAX_CONVERT_W * MAX_CONVERT_H];
static u16 s_RowBuf[BLIT_MAX_DST_W] __attribute__((aligned(4)));
static u16 s_HRow0[BLIT_MAX_DST_W] __attribute__((aligned(4)));
static u16 s_HRow1[BLIT_MAX_DST_W] __attribute__((aligned(4)));
static TBlitCache s_BlitCache;

CRetroHost *CRetroHost::s_pInstance = 0;

CRetroHost::CRetroHost(
    C2DGraphics *pGraphics,
    CAudioManager *pAudio,
    CInputManager *pInput,
    CTimer *pTimer,
    CLogger *pLogger)
:
    m_pGraphics(pGraphics),
    m_pAudio(pAudio),
    m_pInput(pInput),
    m_pTimer(pTimer),
    m_pFrameTimer(0),
    m_pLogger(pLogger),
    m_PixelFormat(RETRO_PIXEL_FORMAT_RGB565),
    m_bExitRequested(FALSE),
    m_bEscapePressed(FALSE),
    m_bStartHoldActive(FALSE),
    m_nStartHoldStartTicks(0),
    m_nStartHoldMs(0),
    m_bSelectHoldActive(FALSE),
    m_nSelectHoldStartTicks(0),
    m_bWaitStartRelease(FALSE),
    m_bWaitSelectRelease(FALSE),
    m_bRawConfirmDown(FALSE),
    m_bRawBackDown(FALSE),
    m_bKeyConfirmDown(FALSE),
    m_nInjectKey(0),
    m_nInjectFramesLeft(0),
    m_nLastRawButton(0),
    m_bFrameSubmitted(FALSE),
    m_nFBPage(0),
    m_nVPageCount(2),
    m_bSwapRB(FALSE),
    m_VideoFilter(VideoFilterSharpBilinear),
    m_bFight6(FALSE),
    m_PadStyle(PadStyleXbox),
    m_bExitBarWasDrawn(FALSE),
    m_bNeedClearBothPages(TRUE),
#ifdef ARM_ALLOW_MULTI_CORE
    m_pVideoWorker(0),
#endif
    m_nLastWidth(0),
    m_nLastHeight(0),
    m_nLastBlitUs(0),
    m_nAvgCoreUs(0),
    m_nAvgBlitUs(0),
    m_nPeakCoreUs(0),
    m_nPeakBlitUs(0),
    m_nCurrentFps(0),
    m_nAudioFramesTotal(0)
{
    memset(&m_AVInfo, 0, sizeof(m_AVInfo));
    ResetPadMaps();
    ClearInputState();
}

CRetroHost::~CRetroHost(void)
{
    if (s_pInstance == this)
        s_pInstance = 0;
}

void CRetroHost::ClearInputState(void)
{
    for (unsigned i = 0; i < RETRO_MAX_PORTS; i++)
    {
        m_bPortKnownGamePad[i] = FALSE;
        m_PadState[i] = 0;
        m_AxisPadState[i] = 0;
        m_AxisDirX[i] = 0;
        m_AxisDirY[i] = 0;
    }
    m_KeyPadState = 0;
    m_bEscapePressed = FALSE;
    m_bStartHoldActive = FALSE;
    m_nStartHoldStartTicks = 0;
    m_nStartHoldMs = 0;
    m_bSelectHoldActive = FALSE;
    m_nSelectHoldStartTicks = 0;
    m_bWaitStartRelease = FALSE;
    m_bWaitSelectRelease = FALSE;
    m_bRawConfirmDown = FALSE;
    m_bRawBackDown = FALSE;
    m_bKeyConfirmDown = FALSE;
    m_nInjectKey = 0;
    m_nInjectFramesLeft = 0;
    m_nLastRawButton = 0;
}

void CRetroHost::RequestExit(void)
{
    m_bExitRequested = TRUE;
}

void CRetroHost::SetGraphics(C2DGraphics *pGraphics)
{
    m_pGraphics = pGraphics;
}

boolean CRetroHost::IsStartPressed(void) const
{
    u16 P1 = m_PadState[0] | m_AxisPadState[0] | m_KeyPadState;
    return (P1 & (u16) (1u << RETRO_DEVICE_ID_JOYPAD_START)) != 0;
}

boolean CRetroHost::IsSelectPressed(void) const
{
    u16 P1 = m_PadState[0] | m_AxisPadState[0] | m_KeyPadState;
    return (P1 & (u16) (1u << RETRO_DEVICE_ID_JOYPAD_SELECT)) != 0;
}

// Returns: 0 = none, 1 = START held 2s (pause menu), 2 = SELECT held 2s (service/DIP menu)
unsigned CRetroHost::UpdateHoldMenus(unsigned nNowTicks)
{
    if (m_bEscapePressed)
    {
        m_bEscapePressed = FALSE;
        return 1u;
    }

    boolean bStart = IsStartPressed();
    if (!bStart)
    {
        m_bWaitStartRelease = FALSE;
        m_bStartHoldActive = FALSE;
        m_nStartHoldMs = 0;
    }
    else if (!m_bWaitStartRelease)
    {
        if (!m_bStartHoldActive)
        {
            m_bStartHoldActive = TRUE;
            m_nStartHoldStartTicks = nNowTicks;
            m_nStartHoldMs = 0;
        }
        else
        {
            m_nStartHoldMs = (nNowTicks - m_nStartHoldStartTicks) / 1000u;
            if (m_nStartHoldMs >= 2000u)
            {
                m_bStartHoldActive = FALSE;
                m_bWaitStartRelease = TRUE;
                return 1u;
            }
        }
    }

    boolean bSelect = IsSelectPressed();
    if (!bSelect)
    {
        m_bWaitSelectRelease = FALSE;
        m_bSelectHoldActive = FALSE;
    }
    else if (!m_bWaitSelectRelease)
    {
        if (!m_bSelectHoldActive)
        {
            m_bSelectHoldActive = TRUE;
            m_nSelectHoldStartTicks = nNowTicks;
        }
        else if (((nNowTicks - m_nSelectHoldStartTicks) / 1000u) >= 2000u)
        {
            m_bSelectHoldActive = FALSE;
            m_bWaitSelectRelease = TRUE;
            return 2u;
        }
    }

    return 0u;
}

void CRetroHost::DrawOverlayCard(
    u8 *pPageBase,
    unsigned nPitchBytes,
    unsigned nDstW,
    unsigned nDstH,
    const char *pTitle,
    const char * const *ppItems,
    unsigned nCount,
    unsigned nSelected,
    const char *pStatusLine,
    boolean bStatusHighlight,
    boolean bUseLarge,
    unsigned nOverrideCardW,
    unsigned nOverrideCardX,
    unsigned nOverrideCardY)
{
    u16 cPanel    = UILogicalToRGB565(UI_COLOR_PANEL);
    u16 cPanelDrk = UILogicalToRGB565(UI_COLOR_PANEL_DARK);
    u16 cAccent   = UILogicalToRGB565(UI_COLOR_ACCENT);
    u16 cBorder   = UILogicalToRGB565(UI_COLOR_BORDER);
    u16 cIce      = UILogicalToRGB565(UI_COLOR_AMBER);
    u16 cText     = UILogicalToRGB565(UI_COLOR_TEXT);
    u16 cDim      = UILogicalToRGB565(UI_COLOR_TEXT_DIM);
    u16 cSelBot   = UILogicalToRGB565(COLOR2D(0, 110, 194));

    boolean bLarge = (nOverrideCardW > 0u) ? bUseLarge : (nDstW >= 900 && nDstH >= 520);
    const TUIFont &TitleFont = bLarge ? UIFontLarge : UIFontMedium;
    const TUIFont &ItemFont  = bLarge ? UIFontMedium : UIFontSmall;

    unsigned nRowH = bLarge ? 52u : 34u;
    unsigned nGap = bLarge ? 12u : 8u;
    unsigned nCardW = (nOverrideCardW > 0u) ? nOverrideCardW : (bLarge ? 460u : 310u);
    if (nOverrideCardW == 0u && nCardW > nDstW - 40u) nCardW = nDstW - 40u;
    unsigned nTitleH = bLarge ? 66u : 44u;
    unsigned nStatusH = (pStatusLine != 0 && pStatusLine[0] != '\0') ? 26u : 0u;
    unsigned nFooterH = bLarge ? 44u : 32u;
    unsigned nCardH = nTitleH + 16u + nCount * nRowH + (nCount - 1u) * nGap + 16u + nStatusH + nFooterH;
    unsigned nCardX = (nOverrideCardW > 0u) ? nOverrideCardX : ((nDstW - nCardW) / 2u);
    unsigned nCardY = (nOverrideCardW > 0u) ? nOverrideCardY : ((nDstH - nCardH) / 2u);

    UIRawRoundShadow(pPageBase, nPitchBytes, nDstW, nDstH, nCardX, nCardY, nCardW, nCardH, 12u);
    UIRawRoundGradientV(pPageBase, nPitchBytes, nDstW, nDstH, nCardX, nCardY, nCardW, nCardH, 12u, cPanel, cPanelDrk);
    UIRawRoundTopHighlight(pPageBase, nPitchBytes, nDstW, nDstH, nCardX, nCardY, nCardW, nCardH, 12u);
    UIRawRoundOutline(pPageBase, nPitchBytes, nDstW, nDstH, nCardX, nCardY, nCardW, nCardH, 12u, cAccent);

    UIRawTextAA(
        pPageBase, nPitchBytes, nDstW, nDstH,
        (int) (nCardX + nCardW / 2u),
        (int) (nCardY + ((nTitleH > TitleFont.nLineHeight) ? ((nTitleH - TitleFont.nLineHeight) / 2u) : 0u)),
        cIce, pTitle, TitleFont, C2DGraphics::AlignCenter);
    UIRawRoundRect(pPageBase, nPitchBytes, nDstW, nDstH, nCardX + 24, nCardY + nTitleH, nCardW - 48, 1, 0u, cBorder);

    unsigned nRowY = nCardY + nTitleH + 16u;
    unsigned nPadX = 24u;
    for (unsigned i = 0; i < nCount; i++)
    {
        boolean bSel = (i == nSelected);
        if (bSel)
        {
            UIRawRoundShadow(pPageBase, nPitchBytes, nDstW, nDstH, nCardX + nPadX, nRowY, nCardW - nPadX * 2, nRowH, 7u);
            UIRawRoundGradientV(pPageBase, nPitchBytes, nDstW, nDstH, nCardX + nPadX, nRowY, nCardW - nPadX * 2, nRowH, 7u, cAccent, cSelBot);
            UIRawRoundTopHighlight(pPageBase, nPitchBytes, nDstW, nDstH, nCardX + nPadX, nRowY, nCardW - nPadX * 2, nRowH, 7u);
            if (nRowH > 12u)
                UIRawRoundRect(pPageBase, nPitchBytes, nDstW, nDstH, nCardX + nPadX + 5, nRowY + 6, 4, nRowH - 12u, 2u, cText);
            UIRawRoundOutline(pPageBase, nPitchBytes, nDstW, nDstH, nCardX + nPadX, nRowY, nCardW - nPadX * 2, nRowH, 7u, cIce);
        }
        else
        {
            UIRawRoundRect(pPageBase, nPitchBytes, nDstW, nDstH, nCardX + nPadX, nRowY, nCardW - nPadX * 2, nRowH, 7u, cPanelDrk);
            UIRawRoundOutline(pPageBase, nPitchBytes, nDstW, nDstH, nCardX + nPadX, nRowY, nCardW - nPadX * 2, nRowH, 7u, cBorder);
        }

        UIRawTextAA(
            pPageBase, nPitchBytes, nDstW, nDstH,
            (int) (nCardX + nCardW / 2u),
            (int) (nRowY + ((nRowH > ItemFont.nLineHeight) ? ((nRowH - ItemFont.nLineHeight) / 2u) : 0u)),
            bSel ? cText : cDim, ppItems[i], ItemFont, C2DGraphics::AlignCenter);

        nRowY += nRowH + nGap;
    }

    if (pStatusLine != 0 && pStatusLine[0] != '\0')
    {
        UIRawTextAA(
            pPageBase, nPitchBytes, nDstW, nDstH,
            (int) (nCardX + nCardW / 2u),
            (int) (nCardY + nCardH - nFooterH - nStatusH + 2u),
            bStatusHighlight ? cIce : cDim, pStatusLine, UIFontSmall, C2DGraphics::AlignCenter);
    }

    // Crisp anti-aliased pill hints centered in the dialog footer.
    {
        unsigned nBg = UILogicalToRGB565(UI_COLOR_BG);
        unsigned nBtnH = bLarge ? 24u : 20u;
        unsigned nBtnY = nCardY + nCardH - nFooterH + (nFooterH - nBtnH) / 2u;
        unsigned nLblY = nCardY + nCardH - nFooterH + ((nFooterH > UIFontSmall.nLineHeight) ? ((nFooterH - UIFontSmall.nLineHeight) / 2u) : 0u);
        unsigned nGroupW = 24u + 6u + UIMeasureText(UIFontSmall, "SELECT") + 20u + 24u + 6u + UIMeasureText(UIFontSmall, "RESUME");
        unsigned nCurX = nCardX + ((nCardW > nGroupW) ? ((nCardW - nGroupW) / 2u) : 12u);

        UIRawPadGlyphPill(pPageBase, nPitchBytes, nDstW, nDstH, nCurX, nBtnY, 24u, nBtnH, cAccent, cIce, (u16) nBg, m_PadStyle, 0u, UIFontSmall);
        nCurX += 30u;
        UIRawTextAA(pPageBase, nPitchBytes, nDstW, nDstH, (int) nCurX, (int) nLblY, cText, "SELECT", UIFontSmall);
        nCurX += UIMeasureText(UIFontSmall, "SELECT") + 20u;

        UIRawPadGlyphPill(pPageBase, nPitchBytes, nDstW, nDstH, nCurX, nBtnY, 24u, nBtnH, cPanelDrk, cAccent, cIce, m_PadStyle, 1u, UIFontSmall);
        nCurX += 30u;
        UIRawTextAA(pPageBase, nPitchBytes, nDstW, nDstH, (int) nCurX, (int) nLblY, cDim, "RESUME", UIFontSmall);
    }
}

// Returns selected item index (0..2) or 0xFF if dismissed with B/ESC.
unsigned CRetroHost::RunOverlayMenu(
    unsigned nMenuType,
    TRetroTickCallback pTickCallback,
    void *pTickContext)
{
#ifdef ARM_ALLOW_MULTI_CORE
    if (m_pVideoWorker != 0 && m_pVideoWorker->IsRunning())
        m_pVideoWorker->Flush();
#endif

    CDisplay *pDisplay = (m_pGraphics != 0) ? m_pGraphics->GetDisplay() : 0;
    CBcmFrameBuffer *pFB = (CBcmFrameBuffer *) pDisplay;
    if (pFB == 0)
        return 0xFFu;

    u8 *pFBBase = (u8 *) (uintptr) pFB->GetBuffer();
    unsigned nDstW = pFB->GetWidth();
    unsigned nDstH = pFB->GetHeight();
    unsigned nPitch = pFB->GetPitch();
    if (pFBBase == 0 || nDstW == 0 || nDstH == 0 || nPitch == 0)
        return 0xFFu;

    // Always draw the overlay onto the page currently scanned out by HDMI.
    unsigned nVisPage = (m_nFBPage + m_nVPageCount - 1u) % m_nVPageCount;
#ifdef ARM_ALLOW_MULTI_CORE
    if (m_pVideoWorker != 0 && m_pVideoWorker->IsRunning())
    {
        unsigned nWP = m_pVideoWorker->GetVisiblePage();
        if (nWP < m_nVPageCount)
            nVisPage = nWP;
    }
#endif
    u8 *pPageBase = pFBBase + nVisPage * nDstH * nPitch;

    boolean bPrevMuted = (m_pAudio != 0) ? m_pAudio->IsMuted() : FALSE;
    if (m_pAudio != 0)
        m_pAudio->SetMuted(TRUE);

    static const char *s_PauseItems[3]   = { "RESUME", "RESET", "QUIT" };
    static const char *s_ServiceItems[3] = { "DIP SWITCHES", "SERVICE MENU", "RESUME" };
    const char *pTitle = (nMenuType == 1u) ? "GAME PAUSED" : "SERVICE MENU";
    const char * const *ppItems = (nMenuType == 1u) ? s_PauseItems : s_ServiceItems;

    char StatusBuf[64];
    const char *pStatusLine = 0;
    boolean bStatusHighlight = FALSE;
    if (nMenuType == 1u)
    {
        CCPUThrottle *pCPU = CCPUThrottle::Get();
        if (pCPU != 0)
        {
#ifdef ARM_ALLOW_MULTI_CORE
            CVideoWorker::LockMailbox();
#endif
            unsigned nTemp = pCPU->GetTemperature();
            unsigned nMHz = pCPU->GetClockRate() / 1000000u;
            unsigned nMaxMHz = pCPU->GetMaxClockRate() / 1000000u;
#ifdef ARM_ALLOW_MULTI_CORE
            CVideoWorker::UnlockMailbox();
#endif
            CString Str;
            Str.Format(
                "%uC %uMHz %uFPS C:%u/%u B:%u/%u",
                nTemp,
                nMHz,
                m_nCurrentFps,
                (m_nAvgCoreUs + 500u) / 1000u,
                (m_nPeakCoreUs + 500u) / 1000u,
                (m_nAvgBlitUs + 500u) / 1000u,
                (m_nPeakBlitUs + 500u) / 1000u);
            strncpy(StatusBuf, (const char *) Str, sizeof(StatusBuf) - 1);
            StatusBuf[sizeof(StatusBuf) - 1] = '\0';
            pStatusLine = StatusBuf;
            bStatusHighlight = (nTemp >= 75u) || (nMaxMHz > 100u && nMHz + 50u < nMaxMHz);
        }
    }

    unsigned nSel = 0;
    boolean bDirty = TRUE;
    boolean bDone = FALSE;
    unsigned nResult = 0xFFu;

    // Snapshot currently held controls so only NEW presses act in the overlay.
    u16 PrevDir = m_PadState[0] | m_AxisPadState[0] | m_KeyPadState;
    boolean bPrevUp   = (PrevDir & (u16) (1u << RETRO_DEVICE_ID_JOYPAD_UP)) != 0;
    boolean bPrevDown = (PrevDir & (u16) (1u << RETRO_DEVICE_ID_JOYPAD_DOWN)) != 0;
    boolean bPrevConf = m_bRawConfirmDown || m_bKeyConfirmDown;
    boolean bPrevBack = m_bRawBackDown || m_bEscapePressed;
    m_bEscapePressed = FALSE;

    // Dim the paused game frame ONCE with a soft deep-blue tint so the modal pops cleanly.
    UIRawDimBackdrop(pPageBase, nPitch, nDstW, nDstH, UILogicalToRGB565(COLOR2D(0, 18, 48)), 9u);

    // Snapshot the dimmed card bounding box into RAM so every selection change
    // renders offscreen and blits atomically on VBlank (zero flicker & zero shadow buildup).
    boolean bLarge = (nDstW >= 900 && nDstH >= 520);
    unsigned nRowH = bLarge ? 52u : 34u;
    unsigned nGap = bLarge ? 12u : 8u;
    unsigned nCardW = bLarge ? 460u : 310u;
    if (nCardW > nDstW - 40u) nCardW = nDstW - 40u;
    unsigned nTitleH = bLarge ? 66u : 44u;
    unsigned nStatusH = (pStatusLine != 0 && pStatusLine[0] != '\0') ? 26u : 0u;
    unsigned nFooterH = bLarge ? 44u : 32u;
    unsigned nCardH = nTitleH + 16u + 3u * nRowH + 2u * nGap + 16u + nStatusH + nFooterH;
    unsigned nCardX = (nDstW - nCardW) / 2u;
    unsigned nCardY = (nDstH - nCardH) / 2u;

    unsigned nBoxX = (nCardX >= 6u) ? (nCardX - 6u) : 0u;
    unsigned nBoxY = (nCardY >= 6u) ? (nCardY - 6u) : 0u;
    unsigned nBoxW = nCardW + 16u;
    unsigned nBoxH = nCardH + 16u;
    if (nBoxX + nBoxW > nDstW) nBoxW = nDstW - nBoxX;
    if (nBoxY + nBoxH > nDstH) nBoxH = nDstH - nBoxY;
    boolean bOffscreen = (nBoxW <= OVERLAY_MAX_W && nBoxH <= OVERLAY_MAX_H);
    if (bOffscreen)
    {
        for (unsigned ry = 0; ry < nBoxH; ry++)
        {
            memcpy(s_OverlayBgBuf + ry * nBoxW,
                   pPageBase + (nBoxY + ry) * nPitch + nBoxX * 2u,
                   nBoxW * 2u);
        }
    }

    while (!bDone && !m_bExitRequested)
    {
        if (bDirty)
        {
            if (bOffscreen)
            {
                // Draw cleanly on RAM scratch buffer centered inside the box.
                memcpy(s_OverlayWorkBuf, s_OverlayBgBuf, nBoxW * nBoxH * 2u);
                DrawOverlayCard((u8 *) s_OverlayWorkBuf, nBoxW * 2u, nBoxW, nBoxH,
                                pTitle, ppItems, 3u, nSel, pStatusLine, bStatusHighlight,
                                bLarge, nCardW, nCardX - nBoxX, nCardY - nBoxY);
#ifdef ARM_ALLOW_MULTI_CORE
                CVideoWorker::LockMailbox();
#endif
                pFB->WaitForVerticalSync();
#ifdef ARM_ALLOW_MULTI_CORE
                CVideoWorker::UnlockMailbox();
#endif
                for (unsigned ry = 0; ry < nBoxH; ry++)
                {
                    memcpy(pPageBase + (nBoxY + ry) * nPitch + nBoxX * 2u,
                           s_OverlayWorkBuf + ry * nBoxW,
                           nBoxW * 2u);
                }
            }
            else
            {
                DrawOverlayCard(pPageBase, nPitch, nDstW, nDstH, pTitle, ppItems, 3u, nSel, pStatusLine, bStatusHighlight);
            }
            bDirty = FALSE;
        }

        if (pTickCallback != 0)
            pTickCallback(pTickContext);

        u16 Dir = m_PadState[0] | m_AxisPadState[0] | m_KeyPadState;
        boolean bUp   = (Dir & (u16) (1u << RETRO_DEVICE_ID_JOYPAD_UP)) != 0;
        boolean bDown = (Dir & (u16) (1u << RETRO_DEVICE_ID_JOYPAD_DOWN)) != 0;
        boolean bConf = m_bRawConfirmDown || m_bKeyConfirmDown;
        boolean bBack = m_bRawBackDown || m_bEscapePressed;

        if (bUp && !bPrevUp)
        {
            nSel = (nSel == 0u) ? 2u : (nSel - 1u);
            bDirty = TRUE;
        }
        else if (bDown && !bPrevDown)
        {
            nSel = (nSel + 1u) % 3u;
            bDirty = TRUE;
        }
        else if (bConf && !bPrevConf)
        {
            nResult = nSel;
            bDone = TRUE;
        }
        else if (bBack && !bPrevBack)
        {
            nResult = 0xFFu;
            bDone = TRUE;
        }

        bPrevUp = bUp;
        bPrevDown = bDown;
        bPrevConf = bConf;
        bPrevBack = bBack;
        m_bEscapePressed = FALSE;

        if (m_pTimer != 0)
            m_pTimer->MsDelay(8);
    }

    if (m_pAudio != 0)
        m_pAudio->SetMuted(bPrevMuted);

    // Remember whether START/SELECT are still physically held so we don't
    // immediately re-open the overlay on resume.
    boolean bStillStart = IsStartPressed();
    boolean bStillSelect = IsSelectPressed();

    // Clear active gameplay inputs so closing the overlay never triggers a coin/punch.
    for (unsigned i = 0; i < RETRO_MAX_PORTS; i++)
    {
        m_PadState[i] = 0;
        m_AxisPadState[i] = 0;
    }
    m_KeyPadState = 0;
    m_bRawConfirmDown = FALSE;
    m_bRawBackDown = FALSE;
    m_bKeyConfirmDown = FALSE;
    m_bEscapePressed = FALSE;
    m_bWaitStartRelease = bStillStart;
    m_bWaitSelectRelease = bStillSelect;
    m_bNeedClearBothPages = TRUE;

    return nResult;
}

boolean CRetroHost::UpdateExitHold(unsigned nNowTicks)
{
    (void) nNowTicks;
    return FALSE;
}

static void SetBit(u16 *pMask, unsigned nBit, boolean bDown)
{
    u16 Bit = (u16) (1u << nBit);
    if (bDown)
        *pMask |= Bit;
    else
        *pMask &= (u16) ~Bit;
}

void CRetroHost::SetSwapRB(boolean bSwapRB)
{
    m_bSwapRB = bSwapRB;
}

boolean CRetroHost::GetSwapRB(void) const
{
    return m_bSwapRB;
}

void CRetroHost::SetVideoFilter(TVideoFilter Filter)
{
    if (Filter < VideoFilterCount)
        m_VideoFilter = Filter;
}

TVideoFilter CRetroHost::GetVideoFilter(void) const
{
    return m_VideoFilter;
}

const char *CRetroHost::GetVideoFilterName(void) const
{
    switch (m_VideoFilter)
    {
    case VideoFilterNearest:       return "Raw";
    case VideoFilterBilinear:      return "Smooth";
    case VideoFilterSharpBilinear: return "Sharp";
    case VideoFilterCRT:           return "CRT";
    default:                       return "Raw";
    }
}

void CRetroHost::SetPadMap(unsigned nPort, const unsigned pMap[ARCADE_PAD_MAP_COUNT])
{
    if (nPort >= RETRO_MAX_PORTS || pMap == 0)
        return;
    for (unsigned i = 0; i < ARCADE_PAD_MAP_COUNT; i++)
        m_PadMap[nPort][i] = pMap[i];
}

const unsigned *CRetroHost::GetPadMap(unsigned nPort) const
{
    if (nPort >= RETRO_MAX_PORTS)
        return 0;
    return m_PadMap[nPort];
}

void CRetroHost::ResetPadMaps(void)
{
    for (unsigned p = 0; p < RETRO_MAX_PORTS; p++)
        CConfigManager::SetDefaultPadMap(m_PadMap[p]);
}

void CRetroHost::SetFrameTimer(CUserTimer *pFrameTimer)
{
    m_pFrameTimer = pFrameTimer;
}

void CRetroHost::SetPadStyle(TPadGlyphStyle Style)
{
    m_PadStyle = Style;
}

void CRetroHost::SleepUntilUs(unsigned nTargetTicks)
{
    if (m_pTimer == 0)
        return;

    if (m_pFrameTimer != 0)
    {
        boolean bArmed = FALSE;
        while (TRUE)
        {
            EnterCritical();
            int nRem = (int) (nTargetTicks - m_pTimer->GetClockTicks());
            if (nRem <= 250)
            {
                LeaveCritical();
                break;
            }

            unsigned nSleepUs = (unsigned) nRem - 150u;
            if (nSleepUs > 50000u)
                nSleepUs = 50000u;

            m_pFrameTimer->Start(nSleepUs);
            bArmed = TRUE;
            // On ARMv7, WFI wakes on any pending IRQ even while IRQs are masked.
            asm volatile ("wfi" ::: "memory");
            LeaveCritical();
        }

        if (bArmed)
            m_pFrameTimer->Start(3600u * USER_CLOCKHZ);
    }

    int nFine = (int) (nTargetTicks - m_pTimer->GetClockTicks());
    if (nFine > 0 && nFine <= 2000)
        m_pTimer->SimpleusDelay((unsigned) nFine);
}

#ifdef ARM_ALLOW_MULTI_CORE
void CRetroHost::SetVideoWorker(CVideoWorker *pWorker)
{
    m_pVideoWorker = pWorker;
}
#endif

void CRetroHost::SetPortIsKnownGamePad(unsigned nPort, boolean bIsKnown)
{
    if (nPort < RETRO_MAX_PORTS)
        m_bPortKnownGamePad[nPort] = bIsKnown;
}

void CRetroHost::HandleInputEvent(const TInputEvent *pEvent)
{
    if (pEvent == 0)
        return;

    if (pEvent->type == InputDeviceDisconnected)
    {
        if (pEvent->device >= 1 && pEvent->device <= RETRO_MAX_PORTS)
        {
            unsigned nPort = pEvent->device - 1;
            m_bPortKnownGamePad[nPort] = FALSE;
            m_PadState[nPort] = 0;
            m_AxisPadState[nPort] = 0;
            m_AxisDirX[nPort] = 0;
            m_AxisDirY[nPort] = 0;
        }
        return;
    }

    if (pEvent->type == InputKeyDown || pEvent->type == InputKeyUp)
    {
        boolean bDown = (pEvent->type == InputKeyDown);
        switch (pEvent->code)
        {
        case 0x52: // Arrow Up
        case 0x1A: // W
            SetBit(&m_KeyPadState, RETRO_DEVICE_ID_JOYPAD_UP, bDown);
            break;
        case 0x51: // Arrow Down
        case 0x16: // S
            SetBit(&m_KeyPadState, RETRO_DEVICE_ID_JOYPAD_DOWN, bDown);
            break;
        case 0x50: // Arrow Left
        case 0x04: // A
            SetBit(&m_KeyPadState, RETRO_DEVICE_ID_JOYPAD_LEFT, bDown);
            break;
        case 0x4F: // Arrow Right
        case 0x07: // D
            SetBit(&m_KeyPadState, RETRO_DEVICE_ID_JOYPAD_RIGHT, bDown);
            break;
        case 0x1D: // Z
        case 0x2C: // Space
            SetBit(&m_KeyPadState, RETRO_DEVICE_ID_JOYPAD_B, bDown);
            break;
        case 0x1B: // X
            SetBit(&m_KeyPadState, RETRO_DEVICE_ID_JOYPAD_A, bDown);
            break;
        case 0x28: // Enter
            m_bKeyConfirmDown = bDown;
            SetBit(&m_KeyPadState, RETRO_DEVICE_ID_JOYPAD_START, bDown);
            break;
        case 0x13: // P
            SetBit(&m_KeyPadState, RETRO_DEVICE_ID_JOYPAD_START, bDown);
            break;
        case 0x2B: // Tab
        case 0x06: // C (Coin)
            SetBit(&m_KeyPadState, RETRO_DEVICE_ID_JOYPAD_SELECT, bDown);
            break;
        case 0x29: // Escape
            m_bEscapePressed = bDown;
            break;
        default:
            break;
        }
        return;
    }

    if (pEvent->device < 1 || pEvent->device > RETRO_MAX_PORTS)
        return;

    unsigned nPort = pEvent->device - 1;

    if (pEvent->type == InputHat)
    {
        SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_UP, FALSE);
        SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_DOWN, FALSE);
        SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_LEFT, FALSE);
        SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_RIGHT, FALSE);

        switch (pEvent->value)
        {
        case 0: SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_UP, TRUE); break;
        case 1:
            SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_UP, TRUE);
            SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_RIGHT, TRUE);
            break;
        case 2: SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_RIGHT, TRUE); break;
        case 3:
            SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_DOWN, TRUE);
            SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_RIGHT, TRUE);
            break;
        case 4: SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_DOWN, TRUE); break;
        case 5:
            SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_DOWN, TRUE);
            SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_LEFT, TRUE);
            break;
        case 6: SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_LEFT, TRUE); break;
        case 7:
            SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_UP, TRUE);
            SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_LEFT, TRUE);
            break;
        default: break;
        }
        return;
    }

    if (pEvent->type == InputButtonDown || pEvent->type == InputButtonUp)
    {
        boolean bDown = (pEvent->type == InputButtonDown);
        unsigned Btn = pEvent->code;

        if (bDown)
            m_nLastRawButton = Btn;

        boolean bA, bB, bX, bY, bL1, bR1, bL2, bR2, bSel, bSta;
        if (m_bPortKnownGamePad[nPort])
        {
            if (Btn == GamePadButtonUp)    SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_UP, bDown);
            if (Btn == GamePadButtonDown)  SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_DOWN, bDown);
            if (Btn == GamePadButtonLeft)  SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_LEFT, bDown);
            if (Btn == GamePadButtonRight) SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_RIGHT, bDown);

            bA   = (Btn == GamePadButtonA);
            bB   = (Btn == GamePadButtonB);
            bX   = (Btn == GamePadButtonX);
            bY   = (Btn == GamePadButtonY);
            bL1  = (Btn == GamePadButtonLB);
            bR1  = (Btn == GamePadButtonRB);
            bL2  = (Btn == GamePadButtonLT);
            bR2  = (Btn == GamePadButtonRT);
            bSel = (Btn == GamePadButtonSelect);
            bSta = (Btn == GamePadButtonStart);
        }
        else
        {
            const unsigned *pM = m_PadMap[nPort];
            bA   = (Btn == pM[PadMapA]);
            bB   = (Btn == pM[PadMapB]);
            bX   = (Btn == pM[PadMapX]);
            bY   = (Btn == pM[PadMapY]);
            bL1  = (Btn == pM[PadMapL1]);
            bR1  = (Btn == pM[PadMapR1]);
            bL2  = (Btn == pM[PadMapL2]);
            bR2  = (Btn == pM[PadMapR2]);
            bSel = (Btn == pM[PadMapSelect]);
            bSta = (Btn == pM[PadMapStart]);
        }

        if (nPort == 0)
        {
            if (bA) m_bRawConfirmDown = bDown;
            if (bB) m_bRawBackDown = bDown;
        }

        // Unified ArcadeOS standard mapping on top of mame2003-plus PAD_CLASSIC
        // (JOYPAD_B=BTN1, JOYPAD_A=BTN2, JOYPAD_Y=BTN3, JOYPAD_X=BTN4, L=BTN5, R=BTN6):
        //  - Capcom 6-btn fighters (bFight6): X/Y/L1 = LP/MP/HP, A/B/R1 = LK/MK/HK
        //  - MK / KOF / all others:           A/B = LP/LK, X/Y = HP/HK, L1 = Block, R1 = Run
        if (m_bFight6)
        {
            if (bX)  SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_B, bDown); // BTN1 (LP)
            if (bY)  SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_A, bDown); // BTN2 (MP)
            if (bL1) SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_Y, bDown); // BTN3 (HP)
            if (bA)  SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_X, bDown); // BTN4 (LK)
            if (bB)  SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_L, bDown); // BTN5 (MK)
            if (bR1) SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_R, bDown); // BTN6 (HK)
        }
        else
        {
            if (bA)  SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_B, bDown); // BTN1 (LP)
            if (bB)  SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_A, bDown); // BTN2 (LK)
            if (bX)  SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_Y, bDown); // BTN3 (HP)
            if (bY)  SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_X, bDown); // BTN4 (HK)
            if (bL1) SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_L, bDown); // BTN5 (Block)
            if (bR1) SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_R, bDown); // BTN6 (Run)
        }
        if (bL2)  SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_L2, bDown);
        if (bR2)  SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_R2, bDown);
        if (bSel) SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_SELECT, bDown);
        if (bSta) SetBit(&m_PadState[nPort], RETRO_DEVICE_ID_JOYPAD_START, bDown);
        return;
    }

    if (pEvent->type == InputAxis && (pEvent->code == 0 || pEvent->code == 1))
    {
        int nMin = GAMEPAD_AXIS_DEFAULT_MINIMUM;
        int nMax = GAMEPAD_AXIS_DEFAULT_MAXIMUM;

        if (m_pInput != 0)
            m_pInput->GetGamePadAxisBounds(pEvent->device, pEvent->code, &nMin, &nMax);

        if (nMax <= nMin)
            return;

        int nCenter = (nMin + nMax) / 2;
        int nHalfSpan = (nMax - nMin) / 2;
        if (nHalfSpan <= 0)
            return;

        int nDelta = pEvent->value - nCenter;
        int nThreshold = (nHalfSpan * 50) / 100;
        int nDir = 0;
        if (nDelta >= nThreshold) nDir = 1;
        else if (nDelta <= -nThreshold) nDir = -1;

        if (pEvent->code == 0)
        {
            m_AxisDirX[nPort] = nDir;
            SetBit(&m_AxisPadState[nPort], RETRO_DEVICE_ID_JOYPAD_LEFT, nDir < 0);
            SetBit(&m_AxisPadState[nPort], RETRO_DEVICE_ID_JOYPAD_RIGHT, nDir > 0);
        }
        else
        {
            m_AxisDirY[nPort] = nDir;
            SetBit(&m_AxisPadState[nPort], RETRO_DEVICE_ID_JOYPAD_UP, nDir < 0);
            SetBit(&m_AxisPadState[nPort], RETRO_DEVICE_ID_JOYPAD_DOWN, nDir > 0);
        }
    }
}

void CRetroHost::LogCallback(enum retro_log_level level, const char *fmt, ...)
{
    if (level < RETRO_LOG_INFO || s_pInstance == 0 || s_pInstance->m_pLogger == 0 || fmt == 0)
        return;

    TLogSeverity Severity = LogNotice;
    switch (level)
    {
    case RETRO_LOG_DEBUG: Severity = LogDebug; break;
    case RETRO_LOG_WARN:  Severity = LogWarning; break;
    case RETRO_LOG_ERROR: Severity = LogError; break;
    default:              Severity = LogNotice; break;
    }

    CString Msg;
    va_list Args;
    va_start(Args, fmt);
    Msg.FormatV(fmt, Args);
    va_end(Args);

    s_pInstance->m_pLogger->Write(FromRetro, Severity, "%s", (const char *) Msg);
}

int CRetroHost::EnvCallback(unsigned cmd, void *data)
{
    if (s_pInstance == 0)
        return 0;

    switch (cmd)
    {
    case RETRO_ENVIRONMENT_GET_CAN_DUPE:
        if (data != 0)
            *((int *) data) = 1;
        return 1;

    case RETRO_ENVIRONMENT_GET_OVERSCAN:
        if (data != 0)
            *((int *) data) = 0;
        return 1;

    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
        if (data == 0)
            return 0;
        {
            enum retro_pixel_format Fmt = *((enum retro_pixel_format *) data);
            if (Fmt == RETRO_PIXEL_FORMAT_RGB565
                || Fmt == RETRO_PIXEL_FORMAT_0RGB1555
                || Fmt == RETRO_PIXEL_FORMAT_XRGB8888)
            {
                s_pInstance->m_PixelFormat = Fmt;
                return 1;
            }
            return 0;
        }

    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
        if (data != 0)
            *((const char **) data) = "SD:/system";
        return 1;

    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
        if (data != 0)
            *((const char **) data) = "SD:/saves";
        return 1;

    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
        if (data != 0)
        {
            struct retro_log_callback *pCb = (struct retro_log_callback *) data;
            pCb->log = LogCallback;
            return 1;
        }
        return 0;

    case RETRO_ENVIRONMENT_SET_VARIABLES:
        return 1;

    case RETRO_ENVIRONMENT_GET_VARIABLE:
        if (data != 0)
        {
            struct retro_variable *pVar = (struct retro_variable *) data;
            if (pVar->key != 0)
            {
                if (strcmp(pVar->key, "mame2003-plus_sample_rate") == 0)
                {
                    pVar->value = "48000";
                    return 1;
                }
                if (strcmp(pVar->key, "mame2003-plus_skip_disclaimer") == 0
                    || strcmp(pVar->key, "mame2003-plus_skip_warnings") == 0
                    || strcmp(pVar->key, "mame2003-plus_core_sys_subfolder") == 0
                    || strcmp(pVar->key, "mame2003-plus_core_save_subfolder") == 0)
                {
                    pVar->value = "enabled";
                    return 1;
                }
                if (strcmp(pVar->key, "mame2003-plus_autosave_hiscore") == 0)
                {
                    pVar->value = "default";
                    return 1;
                }
                if (strcmp(pVar->key, "mame2003-plus_input_interface") == 0)
                {
                    pVar->value = "simultaneous";
                    return 1;
                }
                if (strcmp(pVar->key, "mame2003-plus_brightness") == 0
                    || strcmp(pVar->key, "mame2003-plus_gamma") == 0)
                {
                    pVar->value = "1.0";
                    return 1;
                }
            }
        }
        return 0;

    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
        if (data != 0)
            *((int *) data) = 0;
        return 1;

    case RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME:
        return 1;

    case RETRO_ENVIRONMENT_SET_GEOMETRY:
        if (data != 0)
            s_pInstance->m_AVInfo.geometry = *((const struct retro_game_geometry *) data);
        return 1;

    case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO:
        if (data != 0)
            s_pInstance->m_AVInfo = *((const struct retro_system_av_info *) data);
        return 1;

    case RETRO_ENVIRONMENT_SHUTDOWN:
        s_pInstance->m_bExitRequested = TRUE;
        return 1;

    default:
        return 0;
    }
}

void CRetroHost::ConvertAndBlitFrame(
    const void *pData,
    unsigned nWidth,
    unsigned nHeight,
    size_t nPitchBytes)
{
    if (m_pGraphics == 0 || pData == 0 || nWidth == 0 || nHeight == 0)
        return;

    CBcmFrameBuffer *pFB = (CBcmFrameBuffer *) m_pGraphics->GetDisplay();
    if (pFB == 0)
        return;

    unsigned nDstW = pFB->GetWidth();
    unsigned nDstH = pFB->GetHeight();
    unsigned nPitch = pFB->GetPitch();
    u8 *pFBBase = (u8 *) (uintptr) pFB->GetBuffer();
    if (pFBBase == 0 || nPitch == 0)
        return;

    if (nWidth != m_nLastWidth || nHeight != m_nLastHeight)
    {
        m_bNeedClearBothPages = TRUE;
        m_nLastWidth = nWidth;
        m_nLastHeight = nHeight;
        s_BlitCache.nSrcW = 0;

        if (m_pLogger != 0)
        {
            m_pLogger->Write(
                FromRetro,
                LogNotice,
                "Video: %ux%u fmt=%u pitch=%u -> %ux%u (4:3)",
                nWidth,
                nHeight,
                (unsigned) m_PixelFormat,
                (unsigned) nPitchBytes,
                nDstW,
                nDstH);
        }
    }

    // Hold START for 3s still exits silently without drawing an overlay bar.
    boolean bDrawExit = FALSE;
    boolean bClearTop = FALSE;

    // Use the exact per-game display aspect ratio reported by mame2003-plus
    // (e.g. 3:4 for vertical games like Pac-Man, 4:3 for standard horizontal).
    unsigned nAspectNum = 4u;
    unsigned nAspectDen = 3u;
    float fAR = m_AVInfo.geometry.aspect_ratio;
    if (fAR > 0.1f && fAR < 10.0f)
    {
        nAspectNum = (unsigned) (fAR * 1000.0f + 0.5f);
        nAspectDen = 1000u;
    }

#ifdef ARM_ALLOW_MULTI_CORE
    if (m_pVideoWorker != 0 && m_pVideoWorker->IsRunning())
    {
        unsigned nCopyW = (nWidth <= VIDEO_STAGE_MAX_W) ? nWidth : VIDEO_STAGE_MAX_W;
        unsigned nCopyH = (nHeight <= VIDEO_STAGE_MAX_H) ? nHeight : VIDEO_STAGE_MAX_H;
        u16 *pStage = m_pVideoWorker->BeginFrameBuffer();

        if (m_PixelFormat == RETRO_PIXEL_FORMAT_RGB565)
        {
            size_t nRowBytes = nCopyW * sizeof(u16);
            if (nPitchBytes == nRowBytes)
            {
                memcpy(pStage, pData, nRowBytes * nCopyH);
            }
            else
            {
                for (unsigned y = 0; y < nCopyH; y++)
                {
                    memcpy(
                        pStage + y * nCopyW,
                        (const u8 *) pData + y * nPitchBytes,
                        nRowBytes);
                }
            }
        }
        else if (m_PixelFormat == RETRO_PIXEL_FORMAT_0RGB1555)
        {
            for (unsigned y = 0; y < nCopyH; y++)
            {
                const u16 *pSrcRow = (const u16 *) ((const u8 *) pData + y * nPitchBytes);
                u16 *pOutRow = pStage + y * nCopyW;
                for (unsigned x = 0; x < nCopyW; x++)
                {
                    u16 p = pSrcRow[x];
                    u16 r = (u16) ((p >> 10) & 0x1Fu);
                    u16 g = (u16) ((p >> 5) & 0x1Fu);
                    u16 b = (u16) (p & 0x1Fu);
                    pOutRow[x] = (u16) ((r << 11) | (g << 6) | ((g & 1u) << 5) | b);
                }
            }
        }
        else
        {
            for (unsigned y = 0; y < nCopyH; y++)
            {
                const u32 *pSrcRow = (const u32 *) ((const u8 *) pData + y * nPitchBytes);
                u16 *pOutRow = pStage + y * nCopyW;
                for (unsigned x = 0; x < nCopyW; x++)
                {
                    u32 p = pSrcRow[x];
                    u16 r = (u16) ((p >> 19) & 0x1Fu);
                    u16 g = (u16) ((p >> 10) & 0x3Fu);
                    u16 b = (u16) ((p >> 3) & 0x1Fu);
                    pOutRow[x] = (u16) ((r << 11) | (g << 5) | b);
                }
            }
        }

        TVideoJob Job;
        Job.pFB = pFB;
        Job.pFBBase = pFBBase;
        Job.nDstW = nDstW;
        Job.nDstH = nDstH;
        Job.nDstPitch = nPitch;
        Job.nFBPage = m_nFBPage;
        Job.nVPageCount = m_nVPageCount;
        Job.bClearBothPages = m_bNeedClearBothPages;
        Job.bClearTopStrip = bClearTop;
        Job.nSrcW = nCopyW;
        Job.nSrcH = nCopyH;
        Job.nAspectNum = nAspectNum;
        Job.nAspectDen = nAspectDen;
        Job.nFilter = (unsigned) m_VideoFilter;
        Job.bSwapRB = m_bSwapRB;
        Job.bDrawExitBar = bDrawExit;
        Job.nStartHoldMs = m_nStartHoldMs;

        m_bNeedClearBothPages = FALSE;
        m_bExitBarWasDrawn = bDrawExit;
        m_nFBPage = (m_nFBPage + 1u) % m_nVPageCount;

        m_pVideoWorker->SubmitFrame(Job);
        m_nLastBlitUs = m_pVideoWorker->GetLastBlitUs();
        return;
    }
#endif

    // Single-core fallback path.
    if (m_bNeedClearBothPages)
    {
        memset(pFBBase, 0, nPitch * nDstH * m_nVPageCount);
        m_bNeedClearBothPages = FALSE;
    }

    // Use the exact per-game display aspect ratio reported by the core.
    BlitCachePrepare(&s_BlitCache, nWidth, nHeight, nDstW, nDstH, nAspectNum, nAspectDen, (unsigned) m_VideoFilter);

    u8 *pPageBase = pFBBase + m_nFBPage * nDstH * nPitch;
    unsigned nBlitStart = (m_pTimer != 0) ? m_pTimer->GetClockTicks() : 0;

    if (m_PixelFormat == RETRO_PIXEL_FORMAT_RGB565)
    {
        BlitRGB565Fast(
            pPageBase,
            nPitch,
            &s_BlitCache,
            s_RowBuf,
            s_HRow0,
            s_HRow1,
            (const u16 *) pData,
            (unsigned) (nPitchBytes / sizeof(u16)),
            m_bSwapRB);
    }
    else
    {
        unsigned nCopyW = (nWidth <= MAX_CONVERT_W) ? nWidth : MAX_CONVERT_W;
        unsigned nCopyH = (nHeight <= MAX_CONVERT_H) ? nHeight : MAX_CONVERT_H;

        if (m_PixelFormat == RETRO_PIXEL_FORMAT_0RGB1555)
        {
            for (unsigned y = 0; y < nCopyH; y++)
            {
                const u16 *pSrcRow = (const u16 *) ((const u8 *) pData + y * nPitchBytes);
                u16 *pOutRow = s_ConvertBuf + y * nCopyW;
                for (unsigned x = 0; x < nCopyW; x++)
                {
                    u16 p = pSrcRow[x];
                    u16 r = (u16) ((p >> 10) & 0x1Fu);
                    u16 g = (u16) ((p >> 5) & 0x1Fu);
                    u16 b = (u16) (p & 0x1Fu);
                    pOutRow[x] = (u16) ((r << 11) | (g << 6) | ((g & 1u) << 5) | b);
                }
            }
        }
        else
        {
            for (unsigned y = 0; y < nCopyH; y++)
            {
                const u32 *pSrcRow = (const u32 *) ((const u8 *) pData + y * nPitchBytes);
                u16 *pOutRow = s_ConvertBuf + y * nCopyW;
                for (unsigned x = 0; x < nCopyW; x++)
                {
                    u32 p = pSrcRow[x];
                    u16 r = (u16) ((p >> 19) & 0x1Fu);
                    u16 g = (u16) ((p >> 10) & 0x3Fu);
                    u16 b = (u16) ((p >> 3) & 0x1Fu);
                    pOutRow[x] = (u16) ((r << 11) | (g << 5) | b);
                }
            }
        }

        BlitCachePrepare(&s_BlitCache, nCopyW, nCopyH, nDstW, nDstH, nAspectNum, nAspectDen, (unsigned) m_VideoFilter);
        BlitRGB565Fast(
            pPageBase,
            nPitch,
            &s_BlitCache,
            s_RowBuf,
            s_HRow0,
            s_HRow1,
            s_ConvertBuf,
            nCopyW,
            m_bSwapRB);
    }

    if (m_pTimer != 0)
        m_nLastBlitUs = m_pTimer->GetClockTicks() - nBlitStart;

    if (bDrawExit)
    {
        DrawExitBarDirect(pPageBase, nPitch, nDstW);
        m_bExitBarWasDrawn = TRUE;
    }
    else if (bClearTop)
    {
        memset(pFBBase, 0, nPitch * 22u);
        memset(pFBBase + nDstH * nPitch, 0, nPitch * 22u);
        m_bExitBarWasDrawn = FALSE;
    }

    pFB->SetVirtualOffset(0, m_nFBPage * nDstH);
    pFB->WaitForVerticalSync();
    m_nFBPage = (m_nFBPage + 1u) % m_nVPageCount;
}

void CRetroHost::DrawExitBarDirect(u8 *pPageBase, unsigned nPitchBytes, unsigned nDstW)
{
    unsigned nBarW = (nDstW >= 400) ? 300u : (nDstW / 2u);
    unsigned nBarH = 12u;
    unsigned nBarX = (nDstW - nBarW) / 2u;
    unsigned nBarY = 6u;
    unsigned nFillW = (m_nStartHoldMs >= 3000u) ? nBarW : ((m_nStartHoldMs * nBarW) / 3000u);

    // Same MAME logo blue (#00ADEF) used across the menu UI (RGB565: 0x057D).
    const u16 ColBorder = 0x057Du;
    const u16 ColBg = 0x0086u;
    const u16 ColFill = 0x057Du;

    for (unsigned y = 0; y < nBarH; y++)
    {
        u16 *pRow = (u16 *) (pPageBase + (nBarY + y) * nPitchBytes) + nBarX;
        for (unsigned x = 0; x < nBarW; x++)
        {
            boolean bEdge = (y == 0 || y == nBarH - 1 || x == 0 || x == nBarW - 1);
            if (bEdge)
                pRow[x] = ColBorder;
            else
                pRow[x] = (x < nFillW) ? ColFill : ColBg;
        }
    }
}

void CRetroHost::VideoCallback(
    const void *data,
    unsigned width,
    unsigned height,
    size_t pitch)
{
    if (s_pInstance == 0)
        return;

    if (data != 0)
    {
        s_pInstance->ConvertAndBlitFrame(data, width, height, pitch);
        s_pInstance->m_bFrameSubmitted = TRUE;
    }
}

void CRetroHost::AudioSampleCallback(int16_t left, int16_t right)
{
    int16_t Frame[2] = { left, right };
    AudioBatchCallback(Frame, 1);
}

size_t CRetroHost::AudioBatchCallback(const int16_t *data, size_t frames)
{
    if (s_pInstance == 0 || s_pInstance->m_pAudio == 0 || data == 0 || frames == 0)
        return frames;

    unsigned nPushed = s_pInstance->m_pAudio->PushSamples(data, (unsigned) frames);
    s_pInstance->m_nAudioFramesTotal += nPushed;
    return frames;
}

void CRetroHost::InputPollCallback(void)
{
    // Live input is pushed via HandleInputEvent() before retro_run().
}

int16_t CRetroHost::InputStateCallback(
    unsigned port,
    unsigned device,
    unsigned index,
    unsigned id)
{
    (void) index;

    if (s_pInstance == 0)
        return 0;

    if (device == RETRO_DEVICE_KEYBOARD)
    {
        if (s_pInstance->m_nInjectFramesLeft > 0 && id == s_pInstance->m_nInjectKey)
            return 1;
        return 0;
    }

    if (device != RETRO_DEVICE_JOYPAD || port >= RETRO_MAX_PORTS)
        return 0;

    if (id >= 16)
        return 0;

    u16 Mask = s_pInstance->m_PadState[port] | s_pInstance->m_AxisPadState[port];
    if (port == 0)
        Mask |= s_pInstance->m_KeyPadState;

    return (Mask & (u16) (1u << id)) ? 1 : 0;
}

boolean CRetroHost::RunCore(
    const retro_core_api *pCore,
    const char *pGamePath,
    TRetroTickCallback pTickCallback,
    void *pTickContext,
    TRetroSessionStats *pOutStats)
{
    if (pCore == 0 || m_pGraphics == 0 || m_pTimer == 0)
        return FALSE;

    s_pInstance = this;
    m_bExitRequested = FALSE;
    m_bFrameSubmitted = FALSE;
    m_nFBPage = 0;
    m_nVPageCount = 2;
    {
        CBcmFrameBuffer *pInitFB = (CBcmFrameBuffer *) m_pGraphics->GetDisplay();
        if (pInitFB != 0 && pInitFB->GetHeight() > 0u)
        {
            unsigned nPageBytes = pInitFB->GetPitch() * pInitFB->GetHeight();
            unsigned nPagesH = pInitFB->GetVirtHeight() / pInitFB->GetHeight();
            unsigned nPagesB = (nPageBytes > 0u) ? (pInitFB->GetSize() / nPageBytes) : 1u;
            unsigned nPages = (nPagesH < nPagesB) ? nPagesH : nPagesB;
            if (nPages >= 1u && nPages <= 3u)
                m_nVPageCount = nPages;
        }
    }
    m_bExitBarWasDrawn = FALSE;
    m_bNeedClearBothPages = TRUE;
    m_nLastWidth = 0;
    m_nLastHeight = 0;
    m_nAvgCoreUs = 0;
    m_nAvgBlitUs = 0;
    m_nPeakCoreUs = 0;
    m_nPeakBlitUs = 0;
    m_nCurrentFps = 0;
    m_nAudioFramesTotal = 0;
    m_PixelFormat = RETRO_PIXEL_FORMAT_RGB565;
    s_BlitCache.nSrcW = 0;
    ClearInputState();

    // Register callbacks in the standard libretro order.
    pCore->set_environment(EnvCallback);
    pCore->set_video_refresh(VideoCallback);
    pCore->set_audio_sample(AudioSampleCallback);
    pCore->set_audio_sample_batch(AudioBatchCallback);
    pCore->set_input_poll(InputPollCallback);
    pCore->set_input_state(InputStateCallback);

    struct retro_system_info SysInfo;
    memset(&SysInfo, 0, sizeof(SysInfo));
    pCore->get_system_info(&SysInfo);

    pCore->init();

    m_bFight6 = FALSE;
    if (pGamePath != 0 && pGamePath[0] != '\0')
    {
        TGameMetadata Meta;
        if (CGameDB::Lookup(pGamePath, &Meta))
            m_bFight6 = Meta.bFight6;
    }

    if (pCore->set_controller_port_device != 0)
    {
        for (unsigned port = 0; port < RETRO_MAX_PORTS; port++)
            pCore->set_controller_port_device(port, RETRO_DEVICE_JOYPAD);
    }

    struct retro_game_info GameInfo;
    memset(&GameInfo, 0, sizeof(GameInfo));
    GameInfo.path = pGamePath;

    if (!pCore->load_game(&GameInfo))
    {
        if (m_pLogger != 0)
            m_pLogger->Write(FromRetro, LogError, "Core load_game failed");
        pCore->deinit();
        s_pInstance = 0;
        return FALSE;
    }

    pCore->get_system_av_info(&m_AVInfo);

    double dCoreFps = (m_AVInfo.timing.fps > 10.0 && m_AVInfo.timing.fps < 120.0)
        ? m_AVInfo.timing.fps : 60.0;
    unsigned nTargetFrameUs = (unsigned) (1000000.0 / dCoreFps);

    if (m_pLogger != 0)
    {
        m_pLogger->Write(
            FromRetro,
            LogNotice,
            "Core: %s %ux%u target=%uus",
            SysInfo.library_name ? SysInfo.library_name : "core",
            m_AVInfo.geometry.base_width,
            m_AVInfo.geometry.base_height,
            nTargetFrameUs);
    }

    m_pGraphics->ClearScreen(UI_COLOR_BG);

    unsigned nTotalFrames = 0;
    unsigned nFpsWindowFrames = 0;
    unsigned nFpsWindowStart = m_pTimer->GetClockTicks();
    unsigned nNextFrameTicks = nFpsWindowStart + nTargetFrameUs;
    unsigned nSumCoreUs = 0;
    unsigned nSumBlitUs = 0;
    unsigned nSumWaitUs = 0;
    unsigned nWinPeakCoreUs = 0;
    unsigned nWinPeakBlitUs = 0;
    unsigned nAvgCoreUs = 0;
    unsigned nAvgBlitUs = 0;
    unsigned nAvgWaitUs = 0;

    while (!m_bExitRequested)
    {
        unsigned nFrameStart = m_pTimer->GetClockTicks();

        if (pTickCallback != 0)
            pTickCallback(pTickContext);

        unsigned nMenuReq = UpdateHoldMenus(nFrameStart);
        if (nMenuReq != 0u)
        {
            unsigned nChoice = RunOverlayMenu(nMenuReq, pTickCallback, pTickContext);
            if (nMenuReq == 1u)
            {
                // Pause Menu: 0 = RESUME, 1 = RESET, 2 = QUIT
                if (nChoice == 1u && pCore->reset != 0)
                    pCore->reset();
                else if (nChoice == 2u)
                    break;
            }
            else if (nMenuReq == 2u)
            {
                // Service Menu: 0 = DIP SWITCHES (TAB), 1 = SERVICE MENU (F2), 2 = RESUME
                if (nChoice == 0u)
                {
                    m_nInjectKey = RETROK_TAB;
                    m_nInjectFramesLeft = 8u;
                }
                else if (nChoice == 1u)
                {
                    m_nInjectKey = RETROK_F2;
                    m_nInjectFramesLeft = 8u;
                }
            }
            nNextFrameTicks = m_pTimer->GetClockTicks() + nTargetFrameUs;
            continue;
        }

        if (m_nInjectFramesLeft > 0u)
            m_nInjectFramesLeft--;

        m_bFrameSubmitted = FALSE;
        m_nLastBlitUs = 0;
        unsigned nCoreStart = m_pTimer->GetClockTicks();
        pCore->run();
        unsigned nCoreEnd = m_pTimer->GetClockTicks();
#ifdef ARM_ALLOW_MULTI_CORE
        boolean bAsync = (m_pVideoWorker != 0 && m_pVideoWorker->IsRunning());
#else
        boolean bAsync = FALSE;
#endif
        unsigned nBlitNow = m_nLastBlitUs;
        unsigned nTotalRun = nCoreEnd - nCoreStart;
        unsigned nCoreNow = bAsync ? nTotalRun : ((nTotalRun >= nBlitNow) ? (nTotalRun - nBlitNow) : 0);

        // Pace strictly to the core's native refresh rate (e.g. 54.7 Hz for MK1/MK2/MK3).
        unsigned nAfterFlip = m_pTimer->GetClockTicks();
        int nWaitUs = (int) (nNextFrameTicks - nAfterFlip);
        unsigned nWaitNow = 0;
        if (nWaitUs > 0 && nWaitUs <= (int) (nTargetFrameUs * 2u))
        {
            nWaitNow = (unsigned) nWaitUs;
            SleepUntilUs(nNextFrameTicks);
            nNextFrameTicks += nTargetFrameUs;
        }
        else
        {
            if (nWaitUs < -(int) nTargetFrameUs)
                nNextFrameTicks = nAfterFlip + nTargetFrameUs;
            else
                nNextFrameTicks += nTargetFrameUs;
        }

        nSumCoreUs += nCoreNow;
        nSumBlitUs += nBlitNow;
        nSumWaitUs += nWaitNow;
        if (nCoreNow > nWinPeakCoreUs) nWinPeakCoreUs = nCoreNow;
        if (nBlitNow > nWinPeakBlitUs) nWinPeakBlitUs = nBlitNow;
        nTotalFrames++;
        nFpsWindowFrames++;

        unsigned nNow = m_pTimer->GetClockTicks();
        unsigned nElapsedFpsUs = nNow - nFpsWindowStart;
        if (nElapsedFpsUs >= 1000000u)
        {
            m_nCurrentFps = (nFpsWindowFrames * 1000000u) / nElapsedFpsUs;
            if (nFpsWindowFrames > 0)
            {
                nAvgCoreUs = nSumCoreUs / nFpsWindowFrames;
                nAvgBlitUs = nSumBlitUs / nFpsWindowFrames;
                nAvgWaitUs = nSumWaitUs / nFpsWindowFrames;
                m_nAvgCoreUs = nAvgCoreUs;
                m_nAvgBlitUs = nAvgBlitUs;
                m_nPeakCoreUs = nWinPeakCoreUs;
                m_nPeakBlitUs = nWinPeakBlitUs;
            }
            nSumCoreUs = 0;
            nSumBlitUs = 0;
            nSumWaitUs = 0;
            nWinPeakCoreUs = 0;
            nWinPeakBlitUs = 0;
            nFpsWindowFrames = 0;
            nFpsWindowStart = nNow;
        }
    }

#ifdef ARM_ALLOW_MULTI_CORE
    if (m_pVideoWorker != 0)
        m_pVideoWorker->Flush();
#endif
    {
        CBcmFrameBuffer *pExitFB = (CBcmFrameBuffer *) m_pGraphics->GetDisplay();
        if (pExitFB != 0)
        {
#ifdef ARM_ALLOW_MULTI_CORE
            CVideoWorker::LockMailbox();
#endif
            pExitFB->SetVirtualOffset(0, 0);
#ifdef ARM_ALLOW_MULTI_CORE
            CVideoWorker::UnlockMailbox();
#endif
        }
    }
    pCore->unload_game();
    pCore->deinit();

    if (pOutStats != 0)
    {
        memset(pOutStats, 0, sizeof(*pOutStats));
        pOutStats->nFramesRun = nTotalFrames;
        pOutStats->nAudioFrames = m_nAudioFramesTotal;
        pOutStats->nFps = m_nCurrentFps;
        pOutStats->nCoreUs = nAvgCoreUs;
        pOutStats->nBlitUs = nAvgBlitUs;
        pOutStats->nVsyncUs = nAvgWaitUs;
        pOutStats->nCoreWidth = m_nLastWidth;
        pOutStats->nCoreHeight = m_nLastHeight;
        if (SysInfo.library_name != 0)
        {
            strncpy(pOutStats->CoreName, SysInfo.library_name, sizeof(pOutStats->CoreName) - 1);
            pOutStats->CoreName[sizeof(pOutStats->CoreName) - 1] = '\0';
        }
    }

    if (m_pLogger != 0)
    {
        m_pLogger->Write(
            FromRetro,
            LogNotice,
            "Core exited: %u frames, %u audio frames",
            nTotalFrames,
            m_nAudioFramesTotal);
    }

    s_pInstance = 0;
    return TRUE;
}
