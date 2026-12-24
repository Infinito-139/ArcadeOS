#include "menumanager.h"
#include "../video/ui_palette.h"

#include <string.h>

static const unsigned CHAR_W = 8;
static const unsigned CHAR_H = 16;

CMenuManager::CMenuManager(void)
:
    m_Page(MenuPageMain),
    m_Selection(0),
    m_GameSelection(0),
    m_EntrySelection(0),
    m_SettingsSelection(0),
    m_LastVisibleRows(8),
    m_pInventory(0),
    m_pVerifyCallback(0),
    m_pVerifyContext(0),
    m_pLaunchTestCore(0),
    m_pLaunchGame(0),
    m_pLaunchContext(0),
    m_pLaunchGameContext(0),
    m_pSettingsChanged(0),
    m_pSettingsChangedContext(0),
    m_pAudio(0),
    m_pRetroHost(0),
    m_bHasVerifyResult(FALSE),
    m_nVerifyFileIndex(0)
{
    memset(&m_VerifyResult, 0, sizeof(m_VerifyResult));
}

void CMenuManager::SetZipInventory(const TZipInventory *pInventory)
{
    m_pInventory = pInventory;
    m_GameSelection = 0;
    m_EntrySelection = 0;
    m_bHasVerifyResult = FALSE;
}

void CMenuManager::SetZipVerifyCallback(
    TZipVerifyCallback pCallback,
    void *pContext)
{
    m_pVerifyCallback = pCallback;
    m_pVerifyContext = pContext;
}

void CMenuManager::SetAudioManager(CAudioManager *pAudio)
{
    m_pAudio = pAudio;
}

void CMenuManager::SetRetroHost(CRetroHost *pRetroHost)
{
    m_pRetroHost = pRetroHost;
}

void CMenuManager::SetLaunchTestCoreCallback(
    TLaunchCoreCallback pCallback,
    void *pContext)
{
    m_pLaunchTestCore = pCallback;
    m_pLaunchContext = pContext;
}

void CMenuManager::SetLaunchGameCallback(
    TLaunchGameCallback pCallback,
    void *pContext)
{
    m_pLaunchGame = pCallback;
    m_pLaunchGameContext = pContext;
}

void CMenuManager::SetSettingsChangedCallback(
    TSettingsChangedCallback pCallback,
    void *pContext)
{
    m_pSettingsChanged = pCallback;
    m_pSettingsChangedContext = pContext;
}

unsigned CMenuManager::GetGameListCount(void) const
{
    if (m_pInventory == 0)
        return 0;

    return m_pInventory->nFileCount;
}

unsigned CMenuManager::GetGameEntriesCount(unsigned nFileIndex) const
{
    if (m_pInventory == 0 || nFileIndex >= m_pInventory->nFileCount)
        return 0;

    unsigned nCount = 0;
    for (unsigned i = 0; i < m_pInventory->nEntryCount; i++)
    {
        if (m_pInventory->Entries[i].nFileIndex == nFileIndex)
            nCount++;
    }

    return nCount;
}

unsigned CMenuManager::GetEntryGlobalIndex(
    unsigned nFileIndex,
    unsigned nLocalIndex) const
{
    if (m_pInventory == 0)
        return ZIP_INVENTORY_MAX_ENTRIES;

    unsigned nSeen = 0;
    for (unsigned i = 0; i < m_pInventory->nEntryCount; i++)
    {
        if (m_pInventory->Entries[i].nFileIndex == nFileIndex)
        {
            if (nSeen == nLocalIndex)
                return i;
            nSeen++;
        }
    }

    return ZIP_INVENTORY_MAX_ENTRIES;
}

const char *CMenuManager::GetZipMethodBadge(
    unsigned nFileIndex,
    T2DColor *pColor) const
{
    if (pColor != 0)
        *pColor = UI_COLOR_TEXT_DIM;

    if (m_pInventory == 0 || nFileIndex >= m_pInventory->nFileCount)
        return "[?]";

    boolean bHasStore = FALSE;
    boolean bHasDeflate = FALSE;
    boolean bHasOther = FALSE;
    unsigned nFound = 0;

    for (unsigned i = 0; i < m_pInventory->nEntryCount; i++)
    {
        const TZipEntryRecord *pEntry = &m_pInventory->Entries[i];
        if (pEntry->nFileIndex != nFileIndex)
            continue;

        nFound++;
        if (pEntry->Method == 0)
            bHasStore = TRUE;
        else if (pEntry->Method == 8)
            bHasDeflate = TRUE;
        else
            bHasOther = TRUE;
    }

    if (nFound == 0)
        return "[EMPTY]";
    if (bHasOther)
    {
        if (pColor != 0) *pColor = UI_COLOR_ERROR;
        return "[UNSUP]";
    }
    if (bHasStore && bHasDeflate)
    {
        if (pColor != 0) *pColor = UI_COLOR_AMBER;
        return "[MIX]";
    }
    if (bHasDeflate)
    {
        if (pColor != 0) *pColor = UI_COLOR_ACCENT;
        return "[DEFL]";
    }
    if (pColor != 0) *pColor = UI_COLOR_OK;
    return "[STORE]";
}

const char *CMenuManager::GetBaseName(const char *pPath)
{
    if (pPath == 0)
        return "";

    const char *pBase = pPath;
    for (unsigned i = 0; pPath[i] != '\0'; i++)
    {
        if (pPath[i] == '/')
            pBase = &pPath[i + 1];
    }

    return pBase;
}

void CMenuManager::AppendText(char *pDest, unsigned nDestSize, const char *pText)
{
    if (pDest == 0 || nDestSize == 0 || pText == 0)
        return;

    unsigned nLen = strlen(pDest);
    for (unsigned i = 0; pText[i] != '\0' && nLen + 1 < nDestSize; i++)
    {
        pDest[nLen++] = pText[i];
    }
    pDest[nLen] = '\0';
}

void CMenuManager::AppendUnsigned(char *pDest, unsigned nDestSize, unsigned nValue)
{
    char Digits[16];
    unsigned nDigits = 0;

    do
    {
        Digits[nDigits++] = '0' + (char) (nValue % 10u);
        nValue /= 10u;
    }
    while (nValue != 0 && nDigits < sizeof(Digits));

    char Text[17];
    unsigned nOut = 0;
    while (nDigits > 0)
        Text[nOut++] = Digits[--nDigits];
    Text[nOut] = '\0';

    AppendText(pDest, nDestSize, Text);
}

void CMenuManager::FormatTruncated(
    char *pDest,
    unsigned nDestSize,
    const char *pText,
    unsigned nMaxChars)
{
    if (pDest == 0 || nDestSize == 0)
        return;

    pDest[0] = '\0';
    if (pText == 0 || nMaxChars == 0)
        return;

    unsigned nLimit = nDestSize - 1;
    if (nMaxChars < nLimit)
        nLimit = nMaxChars;

    unsigned nLen = 0;
    while (pText[nLen] != '\0' && nLen < nLimit)
    {
        pDest[nLen] = pText[nLen];
        nLen++;
    }
    pDest[nLen] = '\0';
}

void CMenuManager::MoveSelection(int nDirection)
{
    if (m_Page == MenuPageMain)
    {
        if (nDirection < 0)
            m_Selection = (m_Selection == 0) ? 3 : m_Selection - 1;
        else
            m_Selection = (m_Selection == 3) ? 0 : m_Selection + 1;
        return;
    }

    if (m_Page == MenuPageSettings)
    {
        if (nDirection < 0)
            m_SettingsSelection = (m_SettingsSelection == 0) ? 4 : m_SettingsSelection - 1;
        else
            m_SettingsSelection = (m_SettingsSelection == 4) ? 0 : m_SettingsSelection + 1;
        return;
    }

    if (m_Page == MenuPageGames)
    {
        unsigned nCount = GetGameListCount();
        if (nCount == 0)
            return;

        if (nDirection < 0)
            m_GameSelection = (m_GameSelection == 0) ? nCount - 1 : m_GameSelection - 1;
        else
            m_GameSelection = (m_GameSelection + 1 >= nCount) ? 0 : m_GameSelection + 1;
        return;
    }

    if (m_Page == MenuPageGameDetails)
    {
        unsigned nCount = GetGameEntriesCount(m_GameSelection);
        if (nCount == 0)
            return;

        if (nDirection < 0)
            m_EntrySelection = (m_EntrySelection == 0) ? nCount - 1 : m_EntrySelection - 1;
        else
            m_EntrySelection = (m_EntrySelection + 1 >= nCount) ? 0 : m_EntrySelection + 1;
    }
}

void CMenuManager::ChangePage(int nDirection)
{
    if (m_Page == MenuPageSettings)
    {
        ToggleSetting();
        return;
    }

    unsigned nStep = (m_LastVisibleRows > 0) ? m_LastVisibleRows : 1;

    if (m_Page == MenuPageGames)
    {
        unsigned nCount = GetGameListCount();
        if (nCount == 0)
            return;

        if (nDirection < 0)
            m_GameSelection = (m_GameSelection >= nStep) ? m_GameSelection - nStep : 0;
        else
            m_GameSelection = (m_GameSelection + nStep < nCount)
                ? m_GameSelection + nStep : nCount - 1;
        return;
    }

    if (m_Page == MenuPageGameDetails)
    {
        unsigned nCount = GetGameEntriesCount(m_GameSelection);
        if (nCount == 0)
            return;

        if (nDirection < 0)
            m_EntrySelection = (m_EntrySelection >= nStep) ? m_EntrySelection - nStep : 0;
        else
            m_EntrySelection = (m_EntrySelection + nStep < nCount)
                ? m_EntrySelection + nStep : nCount - 1;
    }
}

void CMenuManager::ToggleSetting(void)
{
    boolean bChanged = FALSE;

    if (m_SettingsSelection == 0 && m_pAudio != 0)
    {
        TAudioOutput Next = (m_pAudio->GetOutput() == AudioOutputHDMI)
            ? AudioOutputPWM : AudioOutputHDMI;
        m_pAudio->SetOutput(Next);
        bChanged = TRUE;
    }
    else if (m_SettingsSelection == 1 && m_pAudio != 0)
    {
        m_pAudio->SetMuted(!m_pAudio->IsMuted());
        bChanged = TRUE;
    }
    else if (m_SettingsSelection == 3 && m_pRetroHost != 0)
    {
        m_pRetroHost->SetSwapRB(!m_pRetroHost->GetSwapRB());
        bChanged = TRUE;
    }
    else if (m_SettingsSelection == 4 && m_pRetroHost != 0)
    {
        unsigned nNext = ((unsigned) m_pRetroHost->GetVideoFilter() + 1u) % VideoFilterCount;
        m_pRetroHost->SetVideoFilter((TVideoFilter) nNext);
        bChanged = TRUE;
    }

    if (bChanged && m_pSettingsChanged != 0)
        m_pSettingsChanged(m_pSettingsChangedContext);
}

void CMenuManager::ConfirmSelection(void)
{
    if (m_Page == MenuPageMain)
    {
        switch (m_Selection)
        {
        case 0: m_Page = MenuPageGames; break;
        case 1:
            if (m_pLaunchTestCore != 0)
                m_pLaunchTestCore(m_pLaunchContext);
            break;
        case 2: m_Page = MenuPageSettings; break;
        case 3: m_Page = MenuPageAbout; break;
        }
        return;
    }

    if (m_Page == MenuPageSettings)
    {
        if (m_SettingsSelection == 2)
        {
            if (m_pAudio != 0)
                m_pAudio->TriggerTestTone();
        }
        else
        {
            ToggleSetting();
        }
        return;
    }

    if (m_Page == MenuPageGames)
    {
        if (GetGameListCount() > 0 && m_GameSelection < GetGameListCount())
        {
            if (m_pLaunchGame != 0)
            {
                m_pLaunchGame(m_pLaunchGameContext, m_GameSelection);
            }
            else
            {
                m_EntrySelection = 0;
                m_bHasVerifyResult = FALSE;
                m_Page = MenuPageGameDetails;
            }
        }
        return;
    }

    if (m_Page == MenuPageGameDetails && m_pVerifyCallback != 0)
    {
        memset(&m_VerifyResult, 0, sizeof(m_VerifyResult));
        m_nVerifyFileIndex = m_GameSelection;
        m_bHasVerifyResult = m_pVerifyCallback(
            m_pVerifyContext,
            m_GameSelection,
            &m_VerifyResult);
    }
}

void CMenuManager::GoBack(void)
{
    if (m_Page == MenuPageGameDetails)
    {
        m_Page = MenuPageGames;
        return;
    }

    if (m_Page != MenuPageMain)
    {
        m_Page = MenuPageMain;
    }
}

boolean CMenuManager::HandleAction(TInputAction Action)
{
    switch (Action)
    {
    case InputActionUp:
        if (m_Page == MenuPageMain || m_Page == MenuPageGames
            || m_Page == MenuPageGameDetails || m_Page == MenuPageSettings)
        {
            MoveSelection(-1);
            return TRUE;
        }
        return FALSE;

    case InputActionDown:
        if (m_Page == MenuPageMain || m_Page == MenuPageGames
            || m_Page == MenuPageGameDetails || m_Page == MenuPageSettings)
        {
            MoveSelection(1);
            return TRUE;
        }
        return FALSE;

    case InputActionLeft:
        if (m_Page == MenuPageGames || m_Page == MenuPageGameDetails
            || m_Page == MenuPageSettings)
        {
            ChangePage(-1);
            return TRUE;
        }
        return FALSE;

    case InputActionRight:
        if (m_Page == MenuPageGames || m_Page == MenuPageGameDetails
            || m_Page == MenuPageSettings)
        {
            ChangePage(1);
            return TRUE;
        }
        return FALSE;

    case InputActionConfirm:
        if (m_Page == MenuPageMain || m_Page == MenuPageGames
            || m_Page == MenuPageGameDetails || m_Page == MenuPageSettings)
        {
            ConfirmSelection();
            return TRUE;
        }
        return FALSE;

    case InputActionSelect:
    case InputActionStart:
        if (m_Page == MenuPageGames && GetGameListCount() > 0 && m_GameSelection < GetGameListCount())
        {
            m_EntrySelection = 0;
            m_bHasVerifyResult = FALSE;
            m_Page = MenuPageGameDetails;
            return TRUE;
        }
        return FALSE;

    case InputActionBack:
        if (m_Page != MenuPageMain)
        {
            GoBack();
            return TRUE;
        }
        return FALSE;

    default:
        return FALSE;
    }
}

boolean CMenuManager::HandleEvent(const TInputEvent *pEvent)
{
    TInputAction Action = m_ActionMapper.MapEvent(pEvent);
    return HandleAction(Action);
}

void CMenuManager::RenderFrame(C2DGraphics &Graphics, const char *pPageTitle)
{
    unsigned nW = Graphics.GetWidth();
    unsigned nH = Graphics.GetHeight();

    Graphics.ClearScreen(UI_COLOR_BG);

    // Header bar
    Graphics.DrawRect(0, 0, nW, 42, UI_COLOR_HEADER);
    Graphics.DrawRect(0, 42, nW, 2, UI_COLOR_ACCENT);
    Graphics.DrawText(16, 13, UI_COLOR_ACCENT, "ARCADE OS");
    Graphics.DrawText(
        nW - 16,
        13,
        UI_COLOR_TEXT_DIM,
        "RPi3B ARM32 | mame2003-plus | RGB565",
        C2DGraphics::AlignRight);

    // Main panel card
    unsigned nPanelX = 12;
    unsigned nPanelY = 52;
    unsigned nPanelW = (nW > 24) ? (nW - 24) : nW;
    unsigned nPanelH = (nH > 188) ? (nH - 188) : 160;

    Graphics.DrawRect(nPanelX, nPanelY, nPanelW, nPanelH, UI_COLOR_PANEL);
    Graphics.DrawRect(nPanelX, nPanelY, nPanelW, 26, UI_COLOR_PANEL_DARK);
    Graphics.DrawRectOutline(nPanelX, nPanelY, nPanelW, nPanelH, UI_COLOR_BORDER);
    Graphics.DrawText(nPanelX + 12, nPanelY + 5, UI_COLOR_AMBER, pPageTitle);
}

void CMenuManager::RenderMainPage(
    C2DGraphics &Graphics,
    unsigned nX,
    unsigned nY,
    unsigned nW,
    unsigned nH)
{
    static const char *Items[4] =
    {
        "JOGOS",
        "TESTE LIBRETRO (60Hz)",
        "CONFIGURACOES",
        "SOBRE"
    };
    static const char *Hints[4] =
    {
        "Navegar ROMs ZIP e validar CRC-32 / DEFLATE",
        "Executar core interativo Pong via ABI libretro",
        "Saida de audio (HDMI / PWM), mudo e teste sonoro",
        "Informacoes do sistema e target mame2003-plus"
    };

    unsigned nRowY = nY + 36;
    for (unsigned i = 0; i < 4; i++)
    {
        boolean bSelected = (i == m_Selection);
        if (bSelected)
        {
            Graphics.DrawRect(nX + 18, nRowY, nW - 36, 44, UI_COLOR_SELECT_BG);
            Graphics.DrawRect(nX + 18, nRowY, 4, 44, UI_COLOR_ACCENT);
        }
        else
        {
            Graphics.DrawRectOutline(nX + 18, nRowY, nW - 36, 44, UI_COLOR_BORDER);
        }

        Graphics.DrawText(
            nX + 34,
            nRowY + 5,
            bSelected ? UI_COLOR_TEXT : UI_COLOR_TEXT_DIM,
            Items[i]);
        Graphics.DrawText(
            nX + 34,
            nRowY + 23,
            bSelected ? UI_COLOR_ACCENT : UI_COLOR_TEXT_DIM,
            Hints[i]);

        nRowY += 54;
    }

    Graphics.DrawText(
        nX + 16,
        nY + nH - 22,
        UI_COLOR_TEXT_DIM,
        "CIMA/BAIXO: NAVEGAR   ENTER/A: CONFIRMAR   CTRL+ALT+DEL: REINICIAR");
}

void CMenuManager::RenderGamesPage(
    C2DGraphics &Graphics,
    unsigned nX,
    unsigned nY,
    unsigned nW,
    unsigned nH)
{
    unsigned nContentTop = nY + 34;
    unsigned nFooterY = nY + nH - 22;
    unsigned nAvailH = (nFooterY > nContentTop + 22) ? (nFooterY - nContentTop - 22) : 60;
    unsigned nRowH = 20;
    unsigned nVisible = nAvailH / nRowH;
    if (nVisible < 3)
        nVisible = 3;
    m_LastVisibleRows = nVisible;

    unsigned nCount = GetGameListCount();

    if (nCount == 0)
    {
        Graphics.DrawText(
            nX + 20,
            nContentTop + 24,
            UI_COLOR_WARN,
            "Nenhum arquivo .zip valido encontrado em SD:/.");
        Graphics.DrawText(
            nX + 20,
            nContentTop + 48,
            UI_COLOR_TEXT_DIM,
            "Copie romsets do mame2003-plus para SD:/roms/ e reinicie.");
    }
    else
    {
        if (m_GameSelection >= nCount)
            m_GameSelection = nCount - 1;

        unsigned nPage = m_GameSelection / nVisible;
        unsigned nStart = nPage * nVisible;
        unsigned nEnd = nStart + nVisible;
        if (nEnd > nCount)
            nEnd = nCount;

        unsigned nMaxNameChars = (nW > 220) ? ((nW - 220) / CHAR_W) : 16;

        for (unsigned i = nStart; i < nEnd; i++)
        {
            const TZipFileRecord *pFile = &m_pInventory->Files[i];
            unsigned nRowY = nContentTop + (i - nStart) * nRowH;
            boolean bSelected = (i == m_GameSelection);

            if (bSelected)
            {
                Graphics.DrawRect(nX + 8, nRowY, nW - 16, nRowH - 1, UI_COLOR_SELECT_BG);
                Graphics.DrawRect(nX + 8, nRowY, 3, nRowH - 1, UI_COLOR_ACCENT);
            }

            char NameBuf[128];
            FormatTruncated(NameBuf, sizeof(NameBuf), GetBaseName(pFile->Path), nMaxNameChars);
            Graphics.DrawText(
                nX + 18,
                nRowY + 2,
                bSelected ? UI_COLOR_TEXT : UI_COLOR_TEXT_DIM,
                NameBuf);

            char CountBuf[24];
            CountBuf[0] = '\0';
            AppendUnsigned(CountBuf, sizeof(CountBuf), pFile->nEntryCount);
            AppendText(CountBuf, sizeof(CountBuf), " arq");
            Graphics.DrawText(
                nX + nW - 96,
                nRowY + 2,
                UI_COLOR_TEXT_DIM,
                CountBuf,
                C2DGraphics::AlignRight);

            T2DColor BadgeColor = UI_COLOR_TEXT_DIM;
            const char *pBadge = GetZipMethodBadge(i, &BadgeColor);
            Graphics.DrawText(
                nX + nW - 14,
                nRowY + 2,
                BadgeColor,
                pBadge,
                C2DGraphics::AlignRight);
        }

        char PageBuf[64];
        PageBuf[0] = '\0';
        AppendText(PageBuf, sizeof(PageBuf), "Pagina ");
        AppendUnsigned(PageBuf, sizeof(PageBuf), nPage + 1);
        AppendText(PageBuf, sizeof(PageBuf), "/");
        AppendUnsigned(PageBuf, sizeof(PageBuf), (nCount + nVisible - 1) / nVisible);
        if (m_pInventory->bTruncated)
            AppendText(PageBuf, sizeof(PageBuf), " [TRUNCADO]");

        Graphics.DrawText(
            nX + nW - 14,
            nY + 5,
            UI_COLOR_TEXT_DIM,
            PageBuf,
            C2DGraphics::AlignRight);
    }

    Graphics.DrawText(
        nX + 14,
        nFooterY,
        UI_COLOR_TEXT_DIM,
        (m_pLaunchGame != 0)
            ? "ENTER/A: JOGAR   SEL/START: DETALHES   ESQ/DIR: PAGINA   ESC/B: VOLTAR"
            : "CIMA/BAIXO: ITEM   ESQ/DIR: PAGINA   ENTER/A: DETALHES   ESC/B: VOLTAR");
}

void CMenuManager::RenderGameDetailsPage(
    C2DGraphics &Graphics,
    unsigned nX,
    unsigned nY,
    unsigned nW,
    unsigned nH)
{
    if (m_pInventory == 0 || m_GameSelection >= m_pInventory->nFileCount)
    {
        GoBack();
        RenderGamesPage(Graphics, nX, nY, nW, nH);
        return;
    }

    unsigned nContentTop = nY + 34;
    unsigned nStatusY = nY + nH - 42;
    unsigned nFooterY = nY + nH - 22;
    unsigned nAvailH = (nStatusY > nContentTop + 8) ? (nStatusY - nContentTop - 8) : 60;
    unsigned nRowH = 19;
    unsigned nVisible = nAvailH / nRowH;
    if (nVisible < 3)
        nVisible = 3;
    m_LastVisibleRows = nVisible;

    unsigned nEntryCount = GetGameEntriesCount(m_GameSelection);

    if (nEntryCount == 0)
    {
        Graphics.DrawText(
            nX + 20,
            nContentTop + 20,
            UI_COLOR_WARN,
            "Nenhuma entrada listada neste arquivo ZIP.");
    }
    else
    {
        if (m_EntrySelection >= nEntryCount)
            m_EntrySelection = nEntryCount - 1;

        unsigned nPage = m_EntrySelection / nVisible;
        unsigned nStart = nPage * nVisible;
        unsigned nEnd = nStart + nVisible;
        if (nEnd > nEntryCount)
            nEnd = nEntryCount;

        unsigned nMaxNameChars = (nW > 200) ? ((nW - 200) / CHAR_W) : 16;

        for (unsigned local = nStart; local < nEnd; local++)
        {
            unsigned nGlobal = GetEntryGlobalIndex(m_GameSelection, local);
            if (nGlobal >= m_pInventory->nEntryCount)
                break;

            const TZipEntryRecord *pEntry = &m_pInventory->Entries[nGlobal];
            unsigned nRowY = nContentTop + (local - nStart) * nRowH;
            boolean bSelected = (local == m_EntrySelection);

            if (bSelected)
            {
                Graphics.DrawRect(nX + 8, nRowY, nW - 16, nRowH - 1, UI_COLOR_SELECT_BG);
                Graphics.DrawRect(nX + 8, nRowY, 3, nRowH - 1, UI_COLOR_ACCENT);
            }

            char NameBuf[128];
            FormatTruncated(NameBuf, sizeof(NameBuf), pEntry->Name, nMaxNameChars);
            Graphics.DrawText(
                nX + 18,
                nRowY + 2,
                bSelected ? UI_COLOR_TEXT : UI_COLOR_TEXT_DIM,
                NameBuf);

            char SizeBuf[24];
            SizeBuf[0] = '\0';
            AppendUnsigned(SizeBuf, sizeof(SizeBuf), (unsigned) pEntry->UncompressedSize);
            AppendText(SizeBuf, sizeof(SizeBuf), " B");
            Graphics.DrawText(
                nX + nW - 84,
                nRowY + 2,
                UI_COLOR_TEXT_DIM,
                SizeBuf,
                C2DGraphics::AlignRight);

            T2DColor MethodColor =
                (pEntry->Method == 8) ? UI_COLOR_ACCENT :
                (pEntry->Method == 0) ? UI_COLOR_OK : UI_COLOR_ERROR;
            const char *pMethod =
                pEntry->bEncrypted ? "ENC" :
                (pEntry->Method == 0) ? "STR" :
                (pEntry->Method == 8) ? "DEF" : "???";

            Graphics.DrawText(
                nX + nW - 14,
                nRowY + 2,
                MethodColor,
                pMethod,
                C2DGraphics::AlignRight);
        }

        char PageBuf[48];
        PageBuf[0] = '\0';
        AppendText(PageBuf, sizeof(PageBuf), "Pagina ");
        AppendUnsigned(PageBuf, sizeof(PageBuf), nPage + 1);
        AppendText(PageBuf, sizeof(PageBuf), "/");
        AppendUnsigned(PageBuf, sizeof(PageBuf), (nEntryCount + nVisible - 1) / nVisible);
        Graphics.DrawText(
            nX + nW - 14,
            nY + 5,
            UI_COLOR_TEXT_DIM,
            PageBuf,
            C2DGraphics::AlignRight);
    }

    if (m_bHasVerifyResult && m_nVerifyFileIndex == m_GameSelection)
    {
        boolean bOk = (m_VerifyResult.nFailedEntries == 0);
        char VerifyBuf[96];
        VerifyBuf[0] = '\0';
        AppendText(VerifyBuf, sizeof(VerifyBuf), bOk ? "CRC OK: " : "CRC FALHOU: ");
        AppendUnsigned(VerifyBuf, sizeof(VerifyBuf), m_VerifyResult.nOkEntries);
        AppendText(VerifyBuf, sizeof(VerifyBuf), "/");
        AppendUnsigned(VerifyBuf, sizeof(VerifyBuf), m_VerifyResult.nTotalEntries);
        AppendText(VerifyBuf, sizeof(VerifyBuf), " ok  |  ");
        AppendUnsigned(VerifyBuf, sizeof(VerifyBuf), m_VerifyResult.nTotalBytes);
        AppendText(VerifyBuf, sizeof(VerifyBuf), " B  |  ");
        AppendUnsigned(VerifyBuf, sizeof(VerifyBuf), m_VerifyResult.nElapsedMs);
        AppendText(VerifyBuf, sizeof(VerifyBuf), " ms");

        Graphics.DrawText(
            nX + 14,
            nStatusY,
            bOk ? UI_COLOR_OK : UI_COLOR_ERROR,
            VerifyBuf);
    }
    else
    {
        Graphics.DrawText(
            nX + 14,
            nStatusY,
            UI_COLOR_ACCENT,
            "Pressione ENTER/A para testar descompressao DEFLATE + CRC-32");
    }

    Graphics.DrawText(
        nX + 14,
        nFooterY,
        UI_COLOR_TEXT_DIM,
        "CIMA/BAIXO: ITEM   ESQ/DIR: PAGINA   ENTER/A: TESTAR   ESC/B: VOLTAR");
}

void CMenuManager::RenderSettingsPage(
    C2DGraphics &Graphics,
    unsigned nX,
    unsigned nY,
    unsigned nW,
    unsigned nH)
{
    const char *pOutName = (m_pAudio != 0)
        ? ((m_pAudio->GetOutput() == AudioOutputHDMI) ? "HDMI (Digital)" : "PWM (P2 3.5mm)")
        : "Indisponivel";
    const char *pMuteText = (m_pAudio != 0 && m_pAudio->IsMuted())
        ? "MUDO" : "LIGADO";
    const char *pTestText = (m_pAudio != 0 && m_pAudio->IsTonePlaying())
        ? "TOCANDO..." : "EXECUTAR";

    const char *pColorOrder = (m_pRetroHost != 0 && m_pRetroHost->GetSwapRB())
        ? "BGR565 (R<->B)" : "RGB565 (Padrao)";
    const char *pFilterName = (m_pRetroHost != 0)
        ? m_pRetroHost->GetVideoFilterName() : "Indisponivel";

    const char *Labels[5] =
    {
        "Saida de Audio",
        "Estado do Som",
        "Testar Audio (Chime)",
        "Ordem de Cores (Jogo)",
        "Filtro de Video"
    };
    const char *Values[5] = { pOutName, pMuteText, pTestText, pColorOrder, pFilterName };

    unsigned nRowY = nY + 32;
    for (unsigned i = 0; i < 5; i++)
    {
        boolean bSelected = (i == m_SettingsSelection);
        if (bSelected)
        {
            Graphics.DrawRect(nX + 18, nRowY, nW - 36, 32, UI_COLOR_SELECT_BG);
            Graphics.DrawRect(nX + 18, nRowY, 4, 32, UI_COLOR_ACCENT);
        }
        else
        {
            Graphics.DrawRectOutline(nX + 18, nRowY, nW - 36, 32, UI_COLOR_BORDER);
        }

        Graphics.DrawText(
            nX + 34,
            nRowY + 8,
            bSelected ? UI_COLOR_TEXT : UI_COLOR_TEXT_DIM,
            Labels[i]);

        T2DColor ValColor = UI_COLOR_ACCENT;
        if (i == 1 && m_pAudio != 0 && m_pAudio->IsMuted())
            ValColor = UI_COLOR_WARN;

        Graphics.DrawText(
            nX + nW - 34,
            nRowY + 8,
            ValColor,
            Values[i],
            C2DGraphics::AlignRight);

        nRowY += 38;
    }

    char InfoBuf[96];
    InfoBuf[0] = '\0';
    if (m_pAudio != 0 && m_pAudio->IsReady())
    {
        AppendText(InfoBuf, sizeof(InfoBuf), "Driver: OK  |  ");
        AppendUnsigned(InfoBuf, sizeof(InfoBuf), m_pAudio->GetSampleRate());
        AppendText(InfoBuf, sizeof(InfoBuf), " Hz  |  Stereo S16LE  |  Queue ");
        AppendUnsigned(InfoBuf, sizeof(InfoBuf), m_pAudio->GetQueueSizeFrames());
        AppendText(InfoBuf, sizeof(InfoBuf), " frames");
        Graphics.DrawText(nX + 20, nY + 226, UI_COLOR_OK, InfoBuf);
    }
    else
    {
        Graphics.DrawText(
            nX + 20,
            nY + 226,
            UI_COLOR_ERROR,
            "Driver de audio nao inicializado. Tente alternar HDMI/PWM.");
    }

    Graphics.DrawText(
        nX + 20,
        nY + 246,
        UI_COLOR_TEXT_DIM,
        "Sharp Bilinear reduz shimmering mantendo pixels nitidos.");

    Graphics.DrawText(
        nX + 14,
        nY + nH - 22,
        UI_COLOR_TEXT_DIM,
        "CIMA/BAIXO: ITEM   ENTER/A/ESQ/DIR: ALTERAR   ESC/B: VOLTAR");
}

void CMenuManager::RenderAboutPage(
    C2DGraphics &Graphics,
    unsigned nX,
    unsigned nY,
    unsigned nW,
    unsigned nH)
{
    (void) nW;

    Graphics.DrawText(nX + 24, nY + 46, UI_COLOR_ACCENT, "ARCADE OS - BARE-METAL EMULATION SYSTEM");
    Graphics.DrawText(nX + 24, nY + 74, UI_COLOR_TEXT, "Hardware: Raspberry Pi 3 Model B (ARM32)");
    Graphics.DrawText(nX + 24, nY + 96, UI_COLOR_TEXT, "Base: Circle + FatFs + DEFLATE RFC 1951");
#ifdef ARM_ALLOW_MULTI_CORE
    Graphics.DrawText(nX + 24, nY + 118, UI_COLOR_TEXT, "Video: RGB565 Double-Buffer | Blit+Filtros no Core 1");
#else
    Graphics.DrawText(nX + 24, nY + 118, UI_COLOR_TEXT, "Video: Framebuffer RGB565 Double-Buffer + VSync");
#endif
    Graphics.DrawText(nX + 24, nY + 140, UI_COLOR_TEXT, "Audio: HDMI / PWM Stereo S16LE 48 kHz");
#ifdef ARCADEOS_HAS_MAME2003PLUS
    Graphics.DrawText(nX + 24, nY + 162, UI_COLOR_OK, "Core ativo: mame2003-plus FULL (libretro)");
#else
    Graphics.DrawText(nX + 24, nY + 162, UI_COLOR_AMBER, "Core alvo: mame2003-plus (libretro)");
#endif
    Graphics.DrawText(nX + 24, nY + 196, UI_COLOR_TEXT_DIM, "Licenca: GNU General Public License v3.0");

    Graphics.DrawText(
        nX + 14,
        nY + nH - 22,
        UI_COLOR_TEXT_DIM,
        "ESC / B / CIRCLE: VOLTAR");
}

void CMenuManager::Render(C2DGraphics &Graphics)
{
    unsigned nW = Graphics.GetWidth();
    unsigned nH = Graphics.GetHeight();
    unsigned nPanelX = 12;
    unsigned nPanelY = 52;
    unsigned nPanelW = (nW > 24) ? (nW - 24) : nW;
    unsigned nPanelH = (nH > 188) ? (nH - 188) : 160;

    if (m_Page == MenuPageMain)
    {
        RenderFrame(Graphics, "MENU PRINCIPAL");
        RenderMainPage(Graphics, nPanelX, nPanelY, nPanelW, nPanelH);
        return;
    }

    if (m_Page == MenuPageGames)
    {
        RenderFrame(Graphics, "JOGOS - BIBLIOTECA ZIP");
        RenderGamesPage(Graphics, nPanelX, nPanelY, nPanelW, nPanelH);
        return;
    }

    if (m_Page == MenuPageGameDetails)
    {
        char TitleBuf[64];
        TitleBuf[0] = '\0';
        AppendText(TitleBuf, sizeof(TitleBuf), "ROM: ");
        if (m_pInventory != 0 && m_GameSelection < m_pInventory->nFileCount)
        {
            char BaseBuf[48];
            FormatTruncated(
                BaseBuf,
                sizeof(BaseBuf),
                GetBaseName(m_pInventory->Files[m_GameSelection].Path),
                36);
            AppendText(TitleBuf, sizeof(TitleBuf), BaseBuf);
        }
        RenderFrame(Graphics, TitleBuf);
        RenderGameDetailsPage(Graphics, nPanelX, nPanelY, nPanelW, nPanelH);
        return;
    }

    if (m_Page == MenuPageSettings)
    {
        RenderFrame(Graphics, "CONFIGURACOES");
        RenderSettingsPage(Graphics, nPanelX, nPanelY, nPanelW, nPanelH);
        return;
    }

    RenderFrame(Graphics, "SOBRE");
    RenderAboutPage(Graphics, nPanelX, nPanelY, nPanelW, nPanelH);
}
