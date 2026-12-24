#include "retro_host.h"
#include "../metadata/gamedb.h"
#include "../video/ui_palette.h"
#include "../video/video_blit.h"

#include <circle/bcmframebuffer.h>
#include <circle/string.h>
#include <circle/usb/usbgamepad.h>
#include <stdarg.h>
#include <string.h>

static const char FromRetro[] = "RETRO";

static const unsigned MAX_CONVERT_W = 640;
static const unsigned MAX_CONVERT_H = 480;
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
    m_pLogger(pLogger),
    m_PixelFormat(RETRO_PIXEL_FORMAT_RGB565),
    m_bExitRequested(FALSE),
    m_bEscapePressed(FALSE),
    m_bStartHoldActive(FALSE),
    m_nStartHoldStartTicks(0),
    m_nStartHoldMs(0),
    m_nLastRawButton(0),
    m_bFrameSubmitted(FALSE),
    m_bFBPage(FALSE),
    m_bSwapRB(FALSE),
    m_VideoFilter(VideoFilterSharpBilinear),
    m_bFight6(FALSE),
    m_bExitBarWasDrawn(FALSE),
    m_bNeedClearBothPages(TRUE),
#ifdef ARM_ALLOW_MULTI_CORE
    m_pVideoWorker(0),
#endif
    m_nLastWidth(0),
    m_nLastHeight(0),
    m_nLastBlitUs(0),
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
    m_nLastRawButton = 0;
}

void CRetroHost::RequestExit(void)
{
    m_bExitRequested = TRUE;
}

boolean CRetroHost::IsStartPressed(void) const
{
    u16 P1 = m_PadState[0] | m_AxisPadState[0] | m_KeyPadState;
    return (P1 & (u16) (1u << RETRO_DEVICE_ID_JOYPAD_START)) != 0;
}

boolean CRetroHost::UpdateExitHold(unsigned nNowTicks)
{
    if (m_bEscapePressed)
        return TRUE;

    if (!IsStartPressed())
    {
        m_bStartHoldActive = FALSE;
        m_nStartHoldMs = 0;
        return FALSE;
    }

    if (!m_bStartHoldActive)
    {
        m_bStartHoldActive = TRUE;
        m_nStartHoldStartTicks = nNowTicks;
        m_nStartHoldMs = 0;
        return FALSE;
    }

    unsigned nElapsedUs = nNowTicks - m_nStartHoldStartTicks;
    m_nStartHoldMs = nElapsedUs / 1000u;

    return (m_nStartHoldMs >= 3000u);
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
    case VideoFilterNearest:       return "Nearest (Raw)";
    case VideoFilterBilinear:      return "Bilinear";
    case VideoFilterSharpBilinear: return "Sharp Bilinear";
    default:                       return "Nearest";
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

    boolean bDrawExit = (m_bStartHoldActive && m_nStartHoldMs >= 200u);
    boolean bClearTop = (!bDrawExit && m_bExitBarWasDrawn);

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
        Job.bFBPage = m_bFBPage;
        Job.bClearBothPages = m_bNeedClearBothPages;
        Job.bClearTopStrip = bClearTop;
        Job.nSrcW = nCopyW;
        Job.nSrcH = nCopyH;
        Job.nFilter = (unsigned) m_VideoFilter;
        Job.bSwapRB = m_bSwapRB;
        Job.bDrawExitBar = bDrawExit;
        Job.nStartHoldMs = m_nStartHoldMs;

        m_bNeedClearBothPages = FALSE;
        m_bExitBarWasDrawn = bDrawExit;
        m_bFBPage = !m_bFBPage;

        m_pVideoWorker->SubmitFrame(Job);
        m_nLastBlitUs = m_pVideoWorker->GetLastBlitUs();
        return;
    }
#endif

    // Single-core fallback path.
    if (m_bNeedClearBothPages)
    {
        memset(pFBBase, 0, nPitch * nDstH * 2u);
        m_bNeedClearBothPages = FALSE;
    }

    // Force authentic 4:3 arcade CRT aspect ratio.
    BlitCachePrepare(&s_BlitCache, nWidth, nHeight, nDstW, nDstH, 4, 3, (unsigned) m_VideoFilter);

    u8 *pPageBase = pFBBase + (m_bFBPage ? (nDstH * nPitch) : 0u);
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

        BlitCachePrepare(&s_BlitCache, nCopyW, nCopyH, nDstW, nDstH, 4, 3, (unsigned) m_VideoFilter);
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

    pFB->SetVirtualOffset(0, m_bFBPage ? nDstH : 0u);
    m_bFBPage = !m_bFBPage;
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

    if (s_pInstance == 0 || device != RETRO_DEVICE_JOYPAD || port >= RETRO_MAX_PORTS)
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
    m_bFBPage = FALSE;
    m_bExitBarWasDrawn = FALSE;
    m_bNeedClearBothPages = TRUE;
    m_nLastWidth = 0;
    m_nLastHeight = 0;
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
    unsigned nAvgCoreUs = 0;
    unsigned nAvgBlitUs = 0;
    unsigned nAvgWaitUs = 0;

    while (!m_bExitRequested)
    {
        unsigned nFrameStart = m_pTimer->GetClockTicks();

        if (pTickCallback != 0)
            pTickCallback(pTickContext);

        if (UpdateExitHold(nFrameStart))
            break;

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
            m_pTimer->SimpleusDelay((unsigned) nWaitUs);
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
            }
            nSumCoreUs = 0;
            nSumBlitUs = 0;
            nSumWaitUs = 0;
            nFpsWindowFrames = 0;
            nFpsWindowStart = nNow;
        }
    }

#ifdef ARM_ALLOW_MULTI_CORE
    if (m_pVideoWorker != 0)
        m_pVideoWorker->Flush();
#endif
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
