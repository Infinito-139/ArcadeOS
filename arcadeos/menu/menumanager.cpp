#include "menumanager.h"
#include "../metadata/gamedb.h"
#include "../video/ui_palette.h"

#include <string.h>

static const unsigned CHAR_W = 8;
static const unsigned CHAR_H = 16;

CMenuManager::CMenuManager(void)
:
    m_Page(MenuPageGames),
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
    m_nVerifyFileIndex(0),
    m_bRemapping(FALSE),
    m_nRemapPort(0),
    m_nRemapStep(0),
    m_pSettingsMsg(0)
{
    memset(&m_VerifyResult, 0, sizeof(m_VerifyResult));
    memset(m_TempRemap, 0, sizeof(m_TempRemap));
    for (unsigned i = 0; i < ZIP_INVENTORY_MAX_FILES; i++)
        m_SortedOrder[i] = i;
    for (unsigned i = 0; i < INPUT_MAX_GAMEPADS; i++)
        m_bPortKnownGamePad[i] = FALSE;
}

void CMenuManager::SetZipInventory(const TZipInventory *pInventory)
{
    m_pInventory = pInventory;
    m_GameSelection = 0;
    m_EntrySelection = 0;
    m_bHasVerifyResult = FALSE;
    RebuildSortedOrder();
}

int CMenuManager::CompareStringsNoCase(const char *a, const char *b)
{
    if (a == 0) a = "";
    if (b == 0) b = "";

    while (*a != '\0' && *b != '\0')
    {
        unsigned char ca = (unsigned char) *a;
        unsigned char cb = (unsigned char) *b;
        if (ca >= 'A' && ca <= 'Z') ca = (unsigned char) (ca + ('a' - 'A'));
        if (cb >= 'A' && cb <= 'Z') cb = (unsigned char) (cb + ('a' - 'A'));
        if (ca != cb)
            return (int) ca - (int) cb;
        a++;
        b++;
    }

    return (int) (unsigned char) *a - (int) (unsigned char) *b;
}

void CMenuManager::RebuildSortedOrder(void)
{
    unsigned nCount = GetGameListCount();
    if (nCount > ZIP_INVENTORY_MAX_FILES)
        nCount = ZIP_INVENTORY_MAX_FILES;

    for (unsigned i = 0; i < nCount; i++)
        m_SortedOrder[i] = i;

    char FallbackA[64];
    char FallbackB[64];

    // Insertion sort by display title (case-insensitive)
    for (unsigned i = 1; i < nCount; i++)
    {
        unsigned nKeyIdx = m_SortedOrder[i];
        const char *pKeyTitle = CGameDB::GetDisplayTitle(
            m_pInventory->Files[nKeyIdx].Path,
            FallbackA,
            sizeof(FallbackA));

        unsigned j = i;
        while (j > 0)
        {
            unsigned nPrevIdx = m_SortedOrder[j - 1];
            const char *pPrevTitle = CGameDB::GetDisplayTitle(
                m_pInventory->Files[nPrevIdx].Path,
                FallbackB,
                sizeof(FallbackB));

            if (CompareStringsNoCase(pPrevTitle, pKeyTitle) <= 0)
                break;

            m_SortedOrder[j] = nPrevIdx;
            j--;
        }
        m_SortedOrder[j] = nKeyIdx;
    }
}

unsigned CMenuManager::GetSelectedFileIndex(void) const
{
    unsigned nCount = GetGameListCount();
    if (nCount == 0 || m_GameSelection >= nCount)
        return ZIP_INVENTORY_MAX_FILES;
    return m_SortedOrder[m_GameSelection];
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

void CMenuManager::SetPortIsKnownGamePad(unsigned nPort, boolean bIsKnown)
{
    if (nPort < INPUT_MAX_GAMEPADS)
        m_bPortKnownGamePad[nPort] = bIsKnown;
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
            m_Selection = (m_Selection == 0) ? 1 : m_Selection - 1;
        else
            m_Selection = (m_Selection == 1) ? 0 : m_Selection + 1;
        return;
    }

    if (m_Page == MenuPageSettings)
    {
        if (nDirection < 0)
            m_SettingsSelection = (m_SettingsSelection == 0) ? 5 : m_SettingsSelection - 1;
        else
            m_SettingsSelection = (m_SettingsSelection == 5) ? 0 : m_SettingsSelection + 1;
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
        unsigned nCount = GetGameEntriesCount(GetSelectedFileIndex());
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
        unsigned nCount = GetGameEntriesCount(GetSelectedFileIndex());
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
        m_pSettingsMsg = "Saida de audio salva em SD:/arcadeos.cfg";
        bChanged = TRUE;
    }
    else if (m_SettingsSelection == 1 && m_pAudio != 0)
    {
        m_pAudio->SetMuted(!m_pAudio->IsMuted());
        m_pSettingsMsg = "Estado do som salvo em SD:/arcadeos.cfg";
        bChanged = TRUE;
    }
    else if (m_SettingsSelection == 2 && m_pRetroHost != 0)
    {
        unsigned nNext = ((unsigned) m_pRetroHost->GetVideoFilter() + 1u) % VideoFilterCount;
        m_pRetroHost->SetVideoFilter((TVideoFilter) nNext);
        m_pSettingsMsg = "Filtro de video salvo em SD:/arcadeos.cfg";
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
        case 1: m_Page = MenuPageSettings; break;
        }
        return;
    }

    if (m_Page == MenuPageSettings)
    {
        if (m_SettingsSelection == 3)
        {
            m_bRemapping = TRUE;
            m_nRemapPort = 0;
            m_nRemapStep = 0;
            memset(m_TempRemap, 0, sizeof(m_TempRemap));
            m_pSettingsMsg = 0;
            return;
        }
        if (m_SettingsSelection == 4)
        {
            m_bRemapping = TRUE;
            m_nRemapPort = 1;
            m_nRemapStep = 0;
            memset(m_TempRemap, 0, sizeof(m_TempRemap));
            m_pSettingsMsg = 0;
            return;
        }
        if (m_SettingsSelection == 5 && m_pRetroHost != 0)
        {
            m_pRetroHost->ResetPadMaps();
            m_pSettingsMsg = "Controles restaurados para o padrao";
            if (m_pSettingsChanged != 0)
                m_pSettingsChanged(m_pSettingsChangedContext);
            return;
        }

        ToggleSetting();
        return;
    }

    if (m_Page == MenuPageGames)
    {
        unsigned nFileIndex = GetSelectedFileIndex();
        if (nFileIndex < GetGameListCount())
        {
            if (m_pLaunchGame != 0)
            {
                m_pLaunchGame(m_pLaunchGameContext, nFileIndex);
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
        unsigned nFileIndex = GetSelectedFileIndex();
        memset(&m_VerifyResult, 0, sizeof(m_VerifyResult));
        m_nVerifyFileIndex = nFileIndex;
        m_bHasVerifyResult = m_pVerifyCallback(
            m_pVerifyContext,
            nFileIndex,
            &m_VerifyResult);
    }
}

void CMenuManager::GoBack(void)
{
    if (m_Page == MenuPageGameDetails || m_Page == MenuPageSettings)
    {
        m_pSettingsMsg = 0;
        m_Page = MenuPageGames;
        return;
    }
}

boolean CMenuManager::IsRemapping(void) const
{
    return m_bRemapping;
}

boolean CMenuManager::HandleRemapEvent(const TInputEvent *pEvent)
{
    if (!m_bRemapping || pEvent == 0)
        return FALSE;

    // ESC cancels remapping cleanly.
    if (pEvent->type == InputKeyDown && pEvent->code == 0x29)
    {
        m_bRemapping = FALSE;
        m_pSettingsMsg = "Remapeamento cancelado";
        return TRUE;
    }

    if (pEvent->type != InputButtonDown || pEvent->code == 0)
        return FALSE;

    m_TempRemap[m_nRemapStep++] = pEvent->code;
    if (m_nRemapStep >= ARCADE_PAD_MAP_COUNT)
    {
        m_bRemapping = FALSE;
        if (m_pRetroHost != 0)
            m_pRetroHost->SetPadMap(m_nRemapPort, m_TempRemap);
        m_pSettingsMsg = (m_nRemapPort == 0)
            ? "Controle P1 salvo em SD:/arcadeos.cfg"
            : "Controle P2 salvo em SD:/arcadeos.cfg";
        if (m_pSettingsChanged != 0)
            m_pSettingsChanged(m_pSettingsChangedContext);
    }

    return TRUE;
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
        if (m_Page == MenuPageGames)
        {
            m_pSettingsMsg = 0;
            m_Page = MenuPageSettings;
            return TRUE;
        }
        return FALSE;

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
        if (m_Page != MenuPageGames)
        {
            GoBack();
            return TRUE;
        }
        return FALSE;

    default:
        return FALSE;
    }
}

boolean CMenuManager::HandleEvent(const TInputEvent *pEvent, const CInputManager *pInputManager)
{
    boolean bIsKnown = FALSE;
    if (pEvent != 0 && pEvent->device >= 1 && pEvent->device <= INPUT_MAX_GAMEPADS)
        bIsKnown = m_bPortKnownGamePad[pEvent->device - 1];

    const unsigned *pCustomMap = (m_pRetroHost != 0) ? m_pRetroHost->GetPadMap(0) : 0;
    TInputAction Action = m_ActionMapper.MapEvent(pEvent, pInputManager, bIsKnown, pCustomMap);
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
    static const char *Items[2] =
    {
        "JOGOS",
        "CONFIGURACOES"
    };
    static const char *Hints[2] =
    {
        "Selecionar e iniciar jogos da biblioteca MAME",
        "Saida de audio (HDMI / PWM), mudo e filtro de video"
    };

    unsigned nRowY = nY + 36;
    for (unsigned i = 0; i < 2; i++)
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

        unsigned nPlayersX = nW - 18;
        unsigned nYearX = nW - 60;
        unsigned nMfgX = nW - 110;
        unsigned nMfgMaxChars = (nW >= 900) ? 26u : 14u;
        unsigned nRightReserved = (nW >= 900) ? 344u : 244u;
        unsigned nMaxNameChars = (nW > nRightReserved) ? ((nW - nRightReserved) / CHAR_W) : 16u;

        // Column headers (below panel title bar)
        Graphics.DrawText(nX + 18, nContentTop, UI_COLOR_ACCENT, "JOGO");
        Graphics.DrawText(nX + nMfgX, nContentTop, UI_COLOR_ACCENT, "FABRICANTE", C2DGraphics::AlignRight);
        Graphics.DrawText(nX + nYearX, nContentTop, UI_COLOR_ACCENT, "ANO", C2DGraphics::AlignRight);
        Graphics.DrawText(nX + nPlayersX, nContentTop, UI_COLOR_ACCENT, "JOG", C2DGraphics::AlignRight);

        unsigned nListTop = nContentTop + 20;
        unsigned nListAvail = (nFooterY > nListTop + 4) ? (nFooterY - nListTop - 4) : 60;
        nVisible = nListAvail / nRowH;
        if (nVisible < 3)
            nVisible = 3;
        m_LastVisibleRows = nVisible;

        nPage = m_GameSelection / nVisible;
        nStart = nPage * nVisible;
        nEnd = nStart + nVisible;
        if (nEnd > nCount)
            nEnd = nCount;

        for (unsigned i = nStart; i < nEnd; i++)
        {
            unsigned nFileIndex = m_SortedOrder[i];
            const TZipFileRecord *pFile = &m_pInventory->Files[nFileIndex];
            unsigned nRowY = nListTop + (i - nStart) * nRowH;
            boolean bSelected = (i == m_GameSelection);

            if (bSelected)
            {
                Graphics.DrawRect(nX + 8, nRowY, nW - 16, nRowH - 1, UI_COLOR_SELECT_BG);
                Graphics.DrawRect(nX + 8, nRowY, 3, nRowH - 1, UI_COLOR_ACCENT);
            }

            TGameMetadata Meta;
            boolean bHasMeta = CGameDB::Lookup(pFile->Path, &Meta);

            char FallbackBuf[64];
            const char *pTitle = (bHasMeta && Meta.pTitle != 0 && Meta.pTitle[0] != '\0')
                ? Meta.pTitle
                : CGameDB::GetDisplayTitle(pFile->Path, FallbackBuf, sizeof(FallbackBuf));

            char NameBuf[128];
            FormatTruncated(NameBuf, sizeof(NameBuf), pTitle, nMaxNameChars);
            Graphics.DrawText(
                nX + 18,
                nRowY + 2,
                bSelected ? UI_COLOR_TEXT : UI_COLOR_TEXT_DIM,
                NameBuf);

            // Fabricante
            char MfgBuf[40];
            FormatTruncated(
                MfgBuf,
                sizeof(MfgBuf),
                (bHasMeta && Meta.pManufacturer != 0 && Meta.pManufacturer[0] != '\0')
                    ? Meta.pManufacturer : "-",
                nMfgMaxChars);
            Graphics.DrawText(
                nX + nMfgX,
                nRowY + 2,
                bSelected ? UI_COLOR_TEXT : UI_COLOR_TEXT_DIM,
                MfgBuf,
                C2DGraphics::AlignRight);

            // Ano
            char YearBuf[12];
            YearBuf[0] = '\0';
            if (bHasMeta && Meta.nYear > 0)
                AppendUnsigned(YearBuf, sizeof(YearBuf), Meta.nYear);
            else
                AppendText(YearBuf, sizeof(YearBuf), "-");
            Graphics.DrawText(
                nX + nYearX,
                nRowY + 2,
                bSelected ? UI_COLOR_AMBER : UI_COLOR_TEXT_DIM,
                YearBuf,
                C2DGraphics::AlignRight);

            // Numero de jogadores
            char PlayersBuf[12];
            PlayersBuf[0] = '\0';
            if (bHasMeta && Meta.nPlayers > 0)
            {
                AppendUnsigned(PlayersBuf, sizeof(PlayersBuf), Meta.nPlayers);
                AppendText(PlayersBuf, sizeof(PlayersBuf), "P");
            }
            else
            {
                AppendText(PlayersBuf, sizeof(PlayersBuf), "-");
            }
            Graphics.DrawText(
                nX + nPlayersX,
                nRowY + 2,
                bSelected ? UI_COLOR_ACCENT : UI_COLOR_TEXT_DIM,
                PlayersBuf,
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
        "A/ENTER: JOGAR   SELECT: CONFIGURACOES   START: DETALHES   ESQ/DIR: PAGINA");
}

void CMenuManager::RenderGameDetailsPage(
    C2DGraphics &Graphics,
    unsigned nX,
    unsigned nY,
    unsigned nW,
    unsigned nH)
{
    unsigned nSelFile = GetSelectedFileIndex();
    if (m_pInventory == 0 || nSelFile >= m_pInventory->nFileCount)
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

    unsigned nEntryCount = GetGameEntriesCount(nSelFile);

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
            unsigned nGlobal = GetEntryGlobalIndex(nSelFile, local);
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

    if (m_bHasVerifyResult && m_nVerifyFileIndex == nSelFile)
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
    const char *pFilterName = (m_pRetroHost != 0)
        ? m_pRetroHost->GetVideoFilterName() : "Indisponivel";

    const char *Labels[6] =
    {
        "Saida de Audio",
        "Estado do Som",
        "Filtro de Video",
        "Remapear Controle P1",
        "Remapear Controle P2",
        "Restaurar Controles"
    };
    const char *Values[6] =
    {
        pOutName,
        pMuteText,
        pFilterName,
        "INICIAR",
        "INICIAR",
        "PADRAO"
    };

    unsigned nRowY = nY + 32;
    for (unsigned i = 0; i < 6; i++)
    {
        boolean bSelected = (i == m_SettingsSelection);
        if (bSelected)
        {
            Graphics.DrawRect(nX + 18, nRowY, nW - 36, 30, UI_COLOR_SELECT_BG);
            Graphics.DrawRect(nX + 18, nRowY, 4, 30, UI_COLOR_ACCENT);
        }
        else
        {
            Graphics.DrawRectOutline(nX + 18, nRowY, nW - 36, 30, UI_COLOR_BORDER);
        }

        Graphics.DrawText(
            nX + 32,
            nRowY + 7,
            bSelected ? UI_COLOR_TEXT : UI_COLOR_TEXT_DIM,
            Labels[i]);

        T2DColor ValColor = UI_COLOR_ACCENT;
        if (i == 1 && m_pAudio != 0 && m_pAudio->IsMuted())
            ValColor = UI_COLOR_WARN;

        Graphics.DrawText(
            nX + nW - 32,
            nRowY + 7,
            ValColor,
            Values[i],
            C2DGraphics::AlignRight);

        nRowY += 34;
    }

    if (m_pSettingsMsg != 0 && m_pSettingsMsg[0] != '\0')
    {
        Graphics.DrawText(nX + 20, nY + 244, UI_COLOR_OK, m_pSettingsMsg);
    }
    else
    {
        Graphics.DrawText(
            nX + 20,
            nY + 244,
            UI_COLOR_TEXT_DIM,
            "Hi-scores e NVRAM salvos automaticamente em SD:/saves/mame2003-plus/");
    }

    Graphics.DrawText(
        nX + 14,
        nY + nH - 22,
        UI_COLOR_TEXT_DIM,
        "CIMA/BAIXO: ITEM   A/ENTER/ESQ/DIR: ALTERAR   B/ESC: VOLTAR PARA JOGOS");
}

void CMenuManager::RenderRemapOverlay(
    C2DGraphics &Graphics,
    unsigned nX,
    unsigned nY,
    unsigned nW,
    unsigned nH)
{
    static const char *s_StepNames[ARCADE_PAD_MAP_COUNT] =
    {
        "B (Chute / Btn 2)",
        "A (Soco / Btn 1)",
        "Y (Chute Forte / Btn 4)",
        "X (Soco Forte / Btn 3)",
        "L1 (Defesa / Soco Forte)",
        "R1 (Corrida / Chute Forte)",
        "L2 (Extra 1)",
        "R2 (Extra 2)",
        "SELECT (Ficha / Config)",
        "START (Inicio / Sair 3s)"
    };

    unsigned nCardW = (nW > 120) ? (nW - 120) : nW;
    if (nCardW > 540) nCardW = 540;
    unsigned nCardH = 150;
    unsigned nCardX = nX + (nW - nCardW) / 2;
    unsigned nCardY = nY + (nH - nCardH) / 2;

    Graphics.DrawRect(nCardX, nCardY, nCardW, nCardH, UI_COLOR_PANEL_DARK);
    Graphics.DrawRectOutline(nCardX, nCardY, nCardW, nCardH, UI_COLOR_ACCENT);

    Graphics.DrawText(
        nCardX + nCardW / 2,
        nCardY + 22,
        UI_COLOR_ACCENT,
        (m_nRemapPort == 0) ? "REMAPEAR CONTROLE P1" : "REMAPEAR CONTROLE P2",
        C2DGraphics::AlignCenter);

    Graphics.DrawText(
        nCardX + nCardW / 2,
        nCardY + 54,
        UI_COLOR_TEXT_DIM,
        "Pressione no controle o botao para:",
        C2DGraphics::AlignCenter);

    const char *pStepName = (m_nRemapStep < ARCADE_PAD_MAP_COUNT)
        ? s_StepNames[m_nRemapStep] : "";
    Graphics.DrawText(
        nCardX + nCardW / 2,
        nCardY + 80,
        UI_COLOR_AMBER,
        pStepName,
        C2DGraphics::AlignCenter);

    char ProgBuf[48];
    ProgBuf[0] = '\0';
    AppendText(ProgBuf, sizeof(ProgBuf), "Passo ");
    AppendUnsigned(ProgBuf, sizeof(ProgBuf), m_nRemapStep + 1);
    AppendText(ProgBuf, sizeof(ProgBuf), "/10   |   ESC: Cancelar");
    Graphics.DrawText(
        nCardX + nCardW / 2,
        nCardY + 116,
        UI_COLOR_TEXT_DIM,
        ProgBuf,
        C2DGraphics::AlignCenter);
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
        char TitleBuf[96];
        TitleBuf[0] = '\0';
        unsigned nSelFile = GetSelectedFileIndex();
        if (m_pInventory != 0 && nSelFile < m_pInventory->nFileCount)
        {
            char FallbackBuf[64];
            const char *pTitle = CGameDB::GetDisplayTitle(
                m_pInventory->Files[nSelFile].Path,
                FallbackBuf,
                sizeof(FallbackBuf));
            char BaseBuf[64];
            FormatTruncated(BaseBuf, sizeof(BaseBuf), pTitle, 44);
            AppendText(TitleBuf, sizeof(TitleBuf), BaseBuf);

            TGameMetadata Meta;
            if (CGameDB::Lookup(m_pInventory->Files[nSelFile].Path, &Meta))
            {
                if (Meta.nYear > 0)
                {
                    AppendText(TitleBuf, sizeof(TitleBuf), " (");
                    AppendUnsigned(TitleBuf, sizeof(TitleBuf), Meta.nYear);
                    AppendText(TitleBuf, sizeof(TitleBuf), ")");
                }
            }
        }
        else
        {
            AppendText(TitleBuf, sizeof(TitleBuf), "DETALHES DA ROM");
        }
        RenderFrame(Graphics, TitleBuf);
        RenderGameDetailsPage(Graphics, nPanelX, nPanelY, nPanelW, nPanelH);
        return;
    }

    if (m_Page == MenuPageSettings)
    {
        RenderFrame(Graphics, "CONFIGURACOES");
        RenderSettingsPage(Graphics, nPanelX, nPanelY, nPanelW, nPanelH);
        if (m_bRemapping)
            RenderRemapOverlay(Graphics, nPanelX, nPanelY, nPanelW, nPanelH);
        return;
    }

    RenderFrame(Graphics, "SOBRE");
    RenderAboutPage(Graphics, nPanelX, nPanelY, nPanelW, nPanelH);
}
