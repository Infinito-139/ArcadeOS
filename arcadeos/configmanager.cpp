#include "configmanager.h"

#ifdef ARCADEOS_HAS_MAME2003PLUS
#include <wrap_fatfs.h>
#else
#include <fatfs/ff.h>
#endif

#include <string.h>

static void TrimLine(char *pLine)
{
    unsigned nLen = strlen(pLine);
    while (nLen > 0 && (pLine[nLen - 1] == '\r' || pLine[nLen - 1] == '\n'
        || pLine[nLen - 1] == ' ' || pLine[nLen - 1] == '\t'))
    {
        pLine[--nLen] = '\0';
    }
}

static boolean StrEq(const char *a, const char *b)
{
    return strcmp(a, b) == 0;
}

static const char *FilterToString(TVideoFilter Filter)
{
    switch (Filter)
    {
    case VideoFilterNearest:       return "nearest";
    case VideoFilterBilinear:      return "bilinear";
    case VideoFilterSharpBilinear: return "sharp_bilinear";
    default:                       return "sharp_bilinear";
    }
}

static TVideoFilter StringToFilter(const char *pValue)
{
    if (StrEq(pValue, "nearest") || StrEq(pValue, "raw") || StrEq(pValue, "0"))
        return VideoFilterNearest;
    if (StrEq(pValue, "bilinear") || StrEq(pValue, "1"))
        return VideoFilterBilinear;
    return VideoFilterSharpBilinear;
}

static void AppendText(char *pDest, unsigned nDestSize, const char *pText)
{
    if (pDest == 0 || nDestSize == 0 || pText == 0)
        return;

    unsigned nLen = strlen(pDest);
    for (unsigned i = 0; pText[i] != '\0' && nLen + 1 < nDestSize; i++)
        pDest[nLen++] = pText[i];
    pDest[nLen] = '\0';
}

void CConfigManager::SetDefaults(TArcadeConfig *pConfig)
{
    if (pConfig == 0)
        return;

    pConfig->AudioOutput = AudioOutputHDMI;
    pConfig->bAudioMuted = FALSE;
    pConfig->bSwapRB = FALSE;
    pConfig->VideoFilter = VideoFilterSharpBilinear;
}

boolean CConfigManager::Load(TArcadeConfig *pConfig, const char *pPath)
{
    if (pConfig == 0 || pPath == 0)
        return FALSE;

    SetDefaults(pConfig);

    FIL File;
    if (f_open(&File, pPath, FA_READ) != FR_OK)
        return FALSE;

    char Buf[512];
    UINT nRead = 0;
    FRESULT Res = f_read(&File, Buf, sizeof(Buf) - 1, &nRead);
    f_close(&File);

    if (Res != FR_OK)
        return FALSE;

    Buf[nRead] = '\0';

    char *pPos = Buf;
    while (*pPos != '\0')
    {
        char *pEnd = pPos;
        while (*pEnd != '\0' && *pEnd != '\n')
            pEnd++;

        char cSaved = *pEnd;
        *pEnd = '\0';

        TrimLine(pPos);

        if (pPos[0] != '\0' && pPos[0] != '#')
        {
            char *pEq = strchr(pPos, '=');
            if (pEq != 0)
            {
                *pEq = '\0';
                char *pKey = pPos;
                char *pVal = pEq + 1;
                TrimLine(pKey);
                while (*pVal == ' ' || *pVal == '\t')
                    pVal++;

                if (StrEq(pKey, "audio_output"))
                {
                    if (StrEq(pVal, "pwm"))
                        pConfig->AudioOutput = AudioOutputPWM;
                    else
                        pConfig->AudioOutput = AudioOutputHDMI;
                }
                else if (StrEq(pKey, "audio_muted"))
                {
                    pConfig->bAudioMuted = (StrEq(pVal, "1") || StrEq(pVal, "true")) ? TRUE : FALSE;
                }
                else if (StrEq(pKey, "swap_rb"))
                {
                    pConfig->bSwapRB = (StrEq(pVal, "1") || StrEq(pVal, "true")) ? TRUE : FALSE;
                }
                else if (StrEq(pKey, "video_filter"))
                {
                    pConfig->VideoFilter = StringToFilter(pVal);
                }
            }
        }

        if (cSaved == '\0')
            break;
        pPos = pEnd + 1;
    }

    return TRUE;
}

boolean CConfigManager::Save(const TArcadeConfig *pConfig, const char *pPath)
{
    if (pConfig == 0 || pPath == 0)
        return FALSE;

    char Buf[256];
    Buf[0] = '\0';

    AppendText(Buf, sizeof(Buf), "# ArcadeOS configuration\n");
    AppendText(Buf, sizeof(Buf), "audio_output=");
    AppendText(Buf, sizeof(Buf), (pConfig->AudioOutput == AudioOutputPWM) ? "pwm\n" : "hdmi\n");
    AppendText(Buf, sizeof(Buf), "audio_muted=");
    AppendText(Buf, sizeof(Buf), pConfig->bAudioMuted ? "1\n" : "0\n");
    AppendText(Buf, sizeof(Buf), "swap_rb=");
    AppendText(Buf, sizeof(Buf), pConfig->bSwapRB ? "1\n" : "0\n");
    AppendText(Buf, sizeof(Buf), "video_filter=");
    AppendText(Buf, sizeof(Buf), FilterToString(pConfig->VideoFilter));
    AppendText(Buf, sizeof(Buf), "\n");

    FIL File;
    if (f_open(&File, pPath, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK)
        return FALSE;

    UINT nLen = strlen(Buf);
    UINT nWritten = 0;
    FRESULT Res = f_write(&File, Buf, nLen, &nWritten);
    f_close(&File);

    return (Res == FR_OK && nWritten == nLen);
}
