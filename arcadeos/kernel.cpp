#include "kernel.h"
#include "zipreader.h"

#include <circle/string.h>
#include <circle/util.h>
#include <assert.h>

static const char FromKernel[] = "ArcadeOS";

CKernel *CKernel::s_pThis = 0;

static TZipInventory s_ZipInventory;

static boolean ZipTextEquals(const char *pLeft, const char *pRight)
{
    if (pLeft == 0 || pRight == 0)
        return FALSE;

    while (*pLeft != '\0' && *pRight != '\0')
    {
        if (*pLeft != *pRight)
            return FALSE;

        pLeft++;
        pRight++;
    }

    return *pLeft == *pRight;
}

struct TZipTestContext
{
    unsigned nBytes;
};

static boolean CountZipData(
    void *pContext,
    const BYTE *pData,
    unsigned nSize)
{
    if (pContext == 0 || (nSize > 0 && pData == 0))
        return FALSE;

    TZipTestContext *pTest =
        (TZipTestContext *) pContext;

    if (nSize > 0xFFFFFFFFu - pTest->nBytes)
        return FALSE;

    pTest->nBytes += nSize;

    return TRUE;
}

static void RunStoredZipExtractionTest(CLogger *pLogger)
{
    if (pLogger == 0)
        return;

    unsigned FileIndex = ZIP_INVENTORY_MAX_FILES;

    for (unsigned i = 0; i < s_ZipInventory.nFileCount; i++)
    {
        if (ZipTextEquals(
                s_ZipInventory.Files[i].Path,
                "SD:/roms/stored-test.zip"))
        {
            FileIndex = i;
            break;
        }
    }

    if (FileIndex >= s_ZipInventory.nFileCount)
    {
        pLogger->Write(
            FromKernel,
            LogWarning,
            "ZIP STORED TEST: archive not found");

        return;
    }

    unsigned EntryIndex = ZIP_INVENTORY_MAX_ENTRIES;

    for (unsigned i = 0; i < s_ZipInventory.nEntryCount; i++)
    {
        const TZipEntryRecord *pEntry =
            &s_ZipInventory.Entries[i];

        if (pEntry->nFileIndex == FileIndex
            && ZipTextEquals(pEntry->Name, "stored-test.txt"))
        {
            EntryIndex = i;
            break;
        }
    }

    if (EntryIndex >= s_ZipInventory.nEntryCount)
    {
        pLogger->Write(
            FromKernel,
            LogWarning,
            "ZIP STORED TEST: entry not found");

        return;
    }

    const TZipEntryRecord *pEntry =
        &s_ZipInventory.Entries[EntryIndex];

    if (pEntry->UncompressedSize != 72
        || pEntry->CRC32 != 0xEE6439F7)
    {
        pLogger->Write(
            FromKernel,
            LogWarning,
            "ZIP STORED TEST: unexpected metadata");

        return;
    }

    CZipReader ZipReader(pLogger);

    TZipTestContext Context;
    Context.nBytes = 0;

    boolean bExtracted = ZipReader.ExtractStored(
        &s_ZipInventory,
        EntryIndex,
        CountZipData,
        &Context);

    if (bExtracted && Context.nBytes == 72)
    {
        pLogger->Write(
            FromKernel,
            LogNotice,
            "ZIP STORED TEST: PASS bytes=%u",
            Context.nBytes);
    }
    else
    {
        pLogger->Write(
            FromKernel,
            LogError,
            "ZIP STORED TEST: FAIL bytes=%u",
            Context.nBytes);
    }
}

CKernel::CKernel(void)
:
    m_Screen(m_Options.GetWidth(), m_Options.GetHeight()),
    m_Timer(&m_Interrupt),
    m_Logger(m_Options.GetLogLevel(), &m_Timer),
    m_USBHCI(&m_Interrupt, &m_Timer, TRUE),
    m_EMMC(&m_Interrupt, &m_Timer, &m_ActLED),
    m_pKeyboard(0),
    m_nDiagnosticCount(0),
    m_bZipInspected(FALSE),
    m_bZipValid(FALSE),
    m_nZipEntries(0),
    m_ShutdownMode(ShutdownNone)
{
    s_pThis = this;

    s_ZipInventory.nFileCount = 0;
    s_ZipInventory.nEntryCount = 0;
    s_ZipInventory.bTruncated = FALSE;

    for (unsigned i = 0; i < MAX_GAMEPADS; i++)
    {
        m_pGamePad[i] = 0;
    }

    m_ActLED.Blink(5);
}

CKernel::~CKernel(void)
{
    s_pThis = 0;
}

boolean CKernel::Initialize(void)
{
    boolean bOK = TRUE;

    if (bOK)
        bOK = m_Screen.Initialize();

    if (bOK)
        bOK = m_Logger.Initialize(&m_NullDevice);

    if (bOK)
        bOK = m_Interrupt.Initialize();

    if (bOK)
        bOK = m_Timer.Initialize();

    if (bOK)
        bOK = m_USBHCI.Initialize();

    return bOK;
}

TShutdownMode CKernel::Run(void)
{
    const char StartupText[] =
        "\033[2J\033[H"
        "========================================\n"
        "             ARCADE OS\n"
        "========================================\n"
        "\n"
        "       CHECKING SD CARD...\n"
        "\n";

    m_Screen.Write(StartupText, sizeof(StartupText) - 1);

    m_Logger.Write(
        FromKernel,
        LogNotice,
        "ArcadeOS started successfully");

    m_Logger.Write(
        FromKernel,
        LogNotice,
        "Initializing SD card");

    if (!m_EMMC.Initialize())
    {
        m_Logger.Write(
            FromKernel,
            LogWarning,
            "SD card initialization failed");
    }
    else
    {
        FRESULT Result = f_mount(&m_FileSystem, "SD:", 1);

        if (Result == FR_OK)
        {
            m_Logger.Write(
                FromKernel,
                LogNotice,
                "FAT filesystem mounted on SD:");

            ListRootDirectory();

            RunStoredZipExtractionTest(&m_Logger);
        }
        else
        {
            m_Logger.Write(
                FromKernel,
                LogError,
                "FAT mount failed: error %d",
                (int) Result);
        }
    }

    m_Timer.MsDelay(5000);

    const char ScreenText[] =
        "\033[2J\033[H"
        "\n\n"
        "========================================\n"
        "              ARCADE OS                 \n"
        "========================================\n"
        "\n"
        "       BARE METAL ARCADE SYSTEM          \n"
        "\n"
        "       Raspberry Pi 3 Model B            \n"
        "\n"
        "----------------------------------------\n"
        "       HARDWARE INITIALIZATION           \n"
        "----------------------------------------\n"
        "\n"
        "       VIDEO .............. OK           \n"
        "       KERNEL ............. OK           \n"
        "       CIRCLE ............. OK           \n"
        "       USB ................ OK           \n"
        "       SD/FAT ............. CHECK LOG    \n"
        "\n"
        "----------------------------------------\n"
        "       INPUT MANAGER TEST               \n"
        "----------------------------------------\n"
        "\n"
        "       Keyboard: connect USB keyboard    \n"
        "       Gamepads: up to 2 USB devices     \n"
        "\n"
        "       INPUT EVENTS:                     \n"
        "\n";

    m_Screen.Write(ScreenText, sizeof(ScreenText) - 1);

    m_Menu.Render(m_Screen);
    UpdateDiagnostics();
    RenderDiagnostics();

    for (unsigned nCount = 0;
         m_ShutdownMode == ShutdownNone;
         nCount++)
    {
        // Atualiza a árvore USB.
        boolean bUpdated = m_USBHCI.UpdatePlugAndPlay();

        // Detecta o teclado.
        if (bUpdated && m_pKeyboard == 0)
        {
            m_pKeyboard =
                (CUSBKeyboardDevice *)
                m_DeviceNameService.GetDevice("ukbd1", FALSE);

            if (m_pKeyboard != 0)
            {
                m_pKeyboard->RegisterRemovedHandler(
                    KeyboardRemovedHandler);

                m_pKeyboard->RegisterShutdownHandler(
                    ShutdownHandler);

                m_pKeyboard->RegisterKeyStatusHandlerRaw(
                    KeyboardRawHandler,
                    FALSE,
                    this);

                m_Logger.Write(
                    FromKernel,
                    LogNotice,
                    "USB keyboard detected");
            }
        }

        // Detecta até dois gamepads.
        if (bUpdated)
        {
            for (unsigned i = 0; i < MAX_GAMEPADS; i++)
            {
                if (m_pGamePad[i] != 0)
                {
                    continue;
                }

                m_pGamePad[i] =
                    (CUSBGamePadDevice *)
                    m_DeviceNameService.GetDevice(
                        "upad",
                        i + 1,
                        FALSE);

                if (m_pGamePad[i] == 0)
                {
                    continue;
                }

                const TGamePadState *pState =
                    m_pGamePad[i]->GetInitialState();

                if (pState != 0)
                {
                    m_InputManager.GamePadConnected(i, pState);
                }

                m_pGamePad[i]->RegisterRemovedHandler(
                    GamePadRemovedHandler,
                    this);

                m_pGamePad[i]->RegisterStatusHandler(
                    GamePadStatusHandler);

                m_Logger.Write(
                    FromKernel,
                    LogNotice,
                    "USB gamepad detected");
            }
        }

        // Atualiza LEDs do teclado.
        if (m_pKeyboard != 0)
        {
            m_pKeyboard->UpdateLEDs();
        }

        // Processa eventos fora dos callbacks USB.
        ProcessInputEvents();

        if (UpdateDiagnostics())
            RenderDiagnostics();

        m_Screen.Rotor(0, nCount);

        m_Timer.MsDelay(10);
    }

    return m_ShutdownMode;
}

void CKernel::KeyboardRawHandler(
    unsigned char ucModifiers,
    const unsigned char RawKeys[6],
    void *pArg)
{
    CKernel *pThis = (CKernel *) pArg;

    if (pThis == 0)
    {
        return;
    }

    pThis->m_InputManager.KeyboardStatus(
        ucModifiers,
        RawKeys);
}

void CKernel::GamePadStatusHandler(
    unsigned nDeviceIndex,
    const TGamePadState *pState)
{
    if (s_pThis == 0 || pState == 0)
    {
        return;
    }

    s_pThis->m_InputManager.GamePadStatus(
        nDeviceIndex,
        pState);
}

void CKernel::GamePadRemovedHandler(
    CDevice *pDevice,
    void *pContext)
{
    CKernel *pThis = (CKernel *) pContext;

    if (pThis == 0)
    {
        return;
    }

    for (unsigned i = 0; i < MAX_GAMEPADS; i++)
    {
        if (pThis->m_pGamePad[i] == (CUSBGamePadDevice *) pDevice)
        {
            pThis->m_InputManager.GamePadDisconnected(i);

            pThis->m_pGamePad[i] = 0;

            CLogger::Get()->Write(
                FromKernel,
                LogNotice,
                "USB gamepad removed");

            break;
        }
    }
}

void CKernel::KeyboardRemovedHandler(
    CDevice *pDevice,
    void *pContext)
{
    if (s_pThis == 0)
    {
        return;
    }

    s_pThis->m_pKeyboard = 0;

    CLogger::Get()->Write(
        FromKernel,
        LogNotice,
        "USB keyboard removed");
}

void CKernel::ShutdownHandler(void)
{
    if (s_pThis != 0)
    {
        s_pThis->m_ShutdownMode = ShutdownReboot;
    }
}

static boolean IsZipFile(const char *pName)
{
    const char *pDot = 0;

    for (unsigned i = 0; pName[i] != '\0'; i++)
    {
        if (pName[i] == '.')
            pDot = &pName[i];
    }

    if (pDot == 0 ||
        pDot[1] == '\0' ||
        pDot[2] == '\0' ||
        pDot[3] == '\0' ||
        pDot[4] != '\0')
        return FALSE;

    char a = pDot[1];
    char b = pDot[2];
    char c = pDot[3];

    if (a >= 'A' && a <= 'Z') a += 'a' - 'A';
    if (b >= 'A' && b <= 'Z') b += 'a' - 'A';
    if (c >= 'A' && c <= 'Z') c += 'a' - 'A';

    return a == 'z' && b == 'i' && c == 'p' && pDot[4] == '\0';
}

static void WriteUnsigned(CScreenDevice *pScreen, FSIZE_t nValue)
{
    char Digits[24];
    unsigned nDigits = 0;

    do
    {
        Digits[nDigits++] = '0' + (unsigned) (nValue % 10);
        nValue /= 10;
    }
    while (nValue != 0 && nDigits < sizeof(Digits));

    while (nDigits > 0)
    {
        nDigits--;
        pScreen->Write(&Digits[nDigits], 1);
    }
}

void CKernel::ScanDirectory(
    const char *pPath,
    unsigned nDepth,
    unsigned *pTotal,
    unsigned *pDirectories,
    unsigned *pZipFiles,
    unsigned *pDisplayed,
    unsigned nMaxVisible)
{
    const unsigned MAX_ENTRIES = 128;
    const unsigned MAX_DEPTH = 3;
    const unsigned PATH_SIZE = 512;

    if (nDepth > MAX_DEPTH || *pTotal >= MAX_ENTRIES)
        return;

    DIR Directory;
    FILINFO FileInfo;

    FRESULT Result = f_opendir(&Directory, pPath);

    if (Result != FR_OK)
    {
        m_Logger.Write(
            FromKernel,
            LogWarning,
            "Cannot open directory: error %d",
            (int) Result);
        return;
    }

    while (*pTotal < MAX_ENTRIES)
    {
        Result = f_readdir(&Directory, &FileInfo);

        if (Result != FR_OK || FileInfo.fname[0] == '\0')
            break;

        if (FileInfo.fname[0] == '.' &&
            (FileInfo.fname[1] == '\0' ||
             (FileInfo.fname[1] == '.' &&
              FileInfo.fname[2] == '\0')))
            continue;

        (*pTotal)++;

        boolean bIsDirectory = (FileInfo.fattrib & AM_DIR) != 0;
        boolean bIsZip = !bIsDirectory && IsZipFile(FileInfo.fname);

        if (bIsDirectory)
            (*pDirectories)++;

        if (bIsZip)
        {
            (*pZipFiles)++;

            const unsigned ZIP_PATH_SIZE = 512;
            char ZipPath[ZIP_PATH_SIZE];
            unsigned PathLength = 0;
            boolean bPathValid = TRUE;

            while (pPath[PathLength] != '\0')
            {
                if (PathLength >= ZIP_PATH_SIZE - 1)
                {
                    bPathValid = FALSE;
                    break;
                }

                ZipPath[PathLength] = pPath[PathLength];
                PathLength++;
            }

            if (bPathValid &&
                PathLength > 0 &&
                ZipPath[PathLength - 1] != '/')
            {
                if (PathLength >= ZIP_PATH_SIZE - 1)
                    bPathValid = FALSE;
                else
                    ZipPath[PathLength++] = '/';
            }

            for (unsigned i = 0;
                 bPathValid && FileInfo.fname[i] != '\0';
                 i++)
            {
                if (PathLength >= ZIP_PATH_SIZE - 1)
                {
                    bPathValid = FALSE;
                    break;
                }

                ZipPath[PathLength++] = FileInfo.fname[i];
            }

            if (bPathValid)
            {
                ZipPath[PathLength] = '\0';

                CZipReader ZipReader(&m_Logger);
                m_nZipEntries = 0;

                if (s_ZipInventory.nFileCount <
                    ZIP_INVENTORY_MAX_FILES)
                {
                    unsigned FileIndex =
                        s_ZipInventory.nFileCount;

                    m_bZipValid = ZipReader.Inspect(
                        ZipPath,
                        &m_nZipEntries,
                        &s_ZipInventory,
                        FileIndex);

                    s_ZipInventory.nFileCount++;
                }
                else
                {
                    s_ZipInventory.bTruncated = TRUE;
                    m_bZipValid = FALSE;

                    m_Logger.Write(
                        FromKernel,
                        LogWarning,
                        "ZIP inventory file capacity reached");
                }

                m_bZipInspected = TRUE;
            }
            else
            {
                m_Logger.Write(
                    FromKernel,
                    LogWarning,
                    "ZIP path too long: %s",
                    FileInfo.fname);
            }
        }

        if (*pDisplayed < nMaxVisible)
        {
            for (unsigned i = 0; i < nDepth * 2; i++)
                m_Screen.Write(" ", 1);

            const char *pPrefix =
                bIsDirectory ? "DIR  " :
                bIsZip ? "ZIP  " : "FILE ";

            m_Screen.Write(pPrefix, 5);

            unsigned nColumns = m_Screen.GetColumns();
            unsigned nIndent = nDepth * 2 + 5;
            unsigned nLimit = nColumns > nIndent
                ? nColumns - nIndent : 1;

            unsigned nLength = 0;

            while (FileInfo.fname[nLength] != '\0' &&
                   nLength < nLimit)
                nLength++;

            m_Screen.Write(FileInfo.fname, nLength);

            if (bIsZip)
            {
                m_Screen.Write(" [", 2);
                WriteUnsigned(&m_Screen, FileInfo.fsize);
                m_Screen.Write(" bytes]", 7);
            }

            m_Screen.Write("\n", 1);
            (*pDisplayed)++;
        }

        if (bIsDirectory && nDepth < MAX_DEPTH &&
            *pTotal < MAX_ENTRIES)
        {
            char ChildPath[PATH_SIZE];
            unsigned nLength = 0;
            boolean bValid = TRUE;

            while (pPath[nLength] != '\0')
            {
                if (nLength >= PATH_SIZE - 1)
                {
                    bValid = FALSE;
                    break;
                }

                ChildPath[nLength] = pPath[nLength];
                nLength++;
            }

            if (bValid && nLength > 0 &&
                ChildPath[nLength - 1] != '/')
            {
                if (nLength >= PATH_SIZE - 1)
                    bValid = FALSE;
                else
                    ChildPath[nLength++] = '/';
            }

            for (unsigned i = 0; bValid &&
                 FileInfo.fname[i] != '\0'; i++)
            {
                if (nLength >= PATH_SIZE - 1)
                {
                    bValid = FALSE;
                    break;
                }

                ChildPath[nLength++] = FileInfo.fname[i];
            }

            if (bValid && nLength < PATH_SIZE - 1)
            {
                ChildPath[nLength] = '\0';

                ScanDirectory(
                    ChildPath,
                    nDepth + 1,
                    pTotal,
                    pDirectories,
                    pZipFiles,
                    pDisplayed,
                    nMaxVisible);
            }
        }
    }

    f_closedir(&Directory);
}

void CKernel::ListRootDirectory(void)
{
    const char Header[] =
        "\033[2J\033[H"
        "========================================\n"
        "       ARCADE OS - SD SCANNER\n"
        "========================================\n"
        "\n"
        "SD CARD CONTENTS\n"
        "----------------------------------------\n";

    m_Screen.Write(Header, sizeof(Header) - 1);

    s_ZipInventory.nFileCount = 0;
    s_ZipInventory.nEntryCount = 0;
    s_ZipInventory.bTruncated = FALSE;

    m_bZipInspected = FALSE;
    m_bZipValid = FALSE;
    m_nZipEntries = 0;

    unsigned nTotal = 0;
    unsigned nDirectories = 0;
    unsigned nZipFiles = 0;
    unsigned nDisplayed = 0;

    unsigned nRows = m_Screen.GetRows();
    unsigned nMaxVisible = nRows > 12 ? nRows - 12 : 1;

    ScanDirectory(
        "SD:/",
        0,
        &nTotal,
        &nDirectories,
        &nZipFiles,
        &nDisplayed,
        nMaxVisible);

    const char Footer[] =
        "\n----------------------------------------\n"
        "SCAN COMPLETED\n"
        "Entries: ";

    m_Screen.Write(Footer, sizeof(Footer) - 1);
    WriteUnsigned(&m_Screen, nTotal);

    m_Screen.Write("\nDirectories: ", 14);
    WriteUnsigned(&m_Screen, nDirectories);

    m_Screen.Write("\nZIP files: ", 12);
    WriteUnsigned(&m_Screen, nZipFiles);

    const char ReturnText[] =
        "\nReturning to main menu in 5 seconds...\n";
    m_Screen.Write(ReturnText, sizeof(ReturnText) - 1);

    m_Logger.Write(
        FromKernel,
        LogNotice,
        "SD scan: %u entries, %u directories, %u ZIP files",
        nTotal,
        nDirectories,
        nZipFiles);
}


boolean CKernel::UpdateDiagnostics(void)
{
    boolean bUpdated = FALSE;

    TLogSeverity Severity;
    char Source[LOG_MAX_SOURCE];
    char Message[LOG_MAX_MESSAGE];
    time_t Time;
    unsigned HundredthTime;
    int TimeZone;

    while (m_Logger.ReadEvent(
        &Severity,
        Source,
        Message,
        &Time,
        &HundredthTime,
        &TimeZone))
    {
        if (m_nDiagnosticCount < 5)
            m_nDiagnosticCount++;

        if (m_nDiagnosticCount > 1)
        {
            memmove(
                &m_DiagnosticLines[1],
                &m_DiagnosticLines[0],
                (m_nDiagnosticCount - 1) *
                    sizeof(m_DiagnosticLines[0]));
        }

        TDiagnosticLine *pLine = &m_DiagnosticLines[0];

        pLine->Severity = Severity;

        strncpy(pLine->Source, Source, sizeof(pLine->Source) - 1);
        pLine->Source[sizeof(pLine->Source) - 1] = '\0';

        strncpy(pLine->Message, Message, sizeof(pLine->Message) - 1);
        pLine->Message[sizeof(pLine->Message) - 1] = '\0';

        bUpdated = TRUE;
    }

    return bUpdated;
}

static void WriteDiagnosticPart(
    CScreenDevice &Screen,
    const char *pText,
    unsigned *pRemaining)
{
    unsigned nLength = strlen(pText);

    if (nLength > *pRemaining)
        nLength = *pRemaining;

    if (nLength > 0)
    {
        Screen.Write(pText, nLength);
        *pRemaining -= nLength;
    }
}

void CKernel::RenderDiagnostics(void)
{
    unsigned nRows = m_Screen.GetRows();
    unsigned nColumns = m_Screen.GetColumns();

    if (nRows < 7 || nColumns == 0)
        return;

    unsigned nStartRow = nRows - 6;

    static const char Position[] = ";1H\033[K";

    m_Screen.Write("\033[", 2);
    WriteUnsigned(&m_Screen, nStartRow);
    m_Screen.Write(Position, sizeof(Position) - 1);

    static const char Header[] =
        "DIAGNOSTICOS - EVENTOS RECENTES";

    unsigned nRemaining = nColumns;
    WriteDiagnosticPart(m_Screen, Header, &nRemaining);

    for (unsigned i = 0; i < 4; i++)
    {
        m_Screen.Write("\033[", 2);
        WriteUnsigned(&m_Screen, nStartRow + i + 1);
        m_Screen.Write(Position, sizeof(Position) - 1);

        if (i >= m_nDiagnosticCount)
            continue;

        const TDiagnosticLine *pLine = &m_DiagnosticLines[i];

        const char *pSeverity = "[INFO] ";

        switch (pLine->Severity)
        {
        case LogPanic:
        case LogError:
            pSeverity = "[ERROR] ";
            break;

        case LogWarning:
            pSeverity = "[WARN] ";
            break;

        case LogDebug:
            pSeverity = "[DEBUG] ";
            break;

        case LogTrace:
            pSeverity = "[TRACE] ";
            break;

        case LogNotice:
        default:
            pSeverity = "[INFO] ";
            break;
        }

        nRemaining = nColumns;

        WriteDiagnosticPart(m_Screen, pSeverity, &nRemaining);
        WriteDiagnosticPart(m_Screen, pLine->Source, &nRemaining);
        WriteDiagnosticPart(m_Screen, ": ", &nRemaining);
        WriteDiagnosticPart(m_Screen, pLine->Message, &nRemaining);
    }

    m_Screen.Write("\033[", 2);
    WriteUnsigned(&m_Screen, nRows);
    m_Screen.Write(Position, sizeof(Position) - 1);

    nRemaining = nColumns;

    if (!m_bZipInspected)
    {
        WriteDiagnosticPart(m_Screen, "ZIP: NOT INSPECTED", &nRemaining);
    }
    else if (m_bZipValid)
    {
        WriteDiagnosticPart(m_Screen, "ZIP: VALID - entries: ", &nRemaining);
        WriteUnsigned(&m_Screen, m_nZipEntries);
    }
    else
    {
        WriteDiagnosticPart(m_Screen, "ZIP: INVALID", &nRemaining);
    }
}

void CKernel::ProcessInputEvents(void)
{
    static unsigned AxisEventCount = 0;

    TInputEvent Event;

    while (m_InputManager.GetNextEvent(&Event))
    {
        if (Event.type == InputHat)
        {
            m_Logger.Write(
                FromKernel,
                LogNotice,
                "PAD %u HAT %u = %d",
                (unsigned) Event.device,
                Event.code,
                Event.value);
        }
        else if (Event.type == InputAxis)
        {
            ++AxisEventCount;

            if ((AxisEventCount & 3U) == 0)
            {
                m_Logger.Write(
                    FromKernel,
                    LogNotice,
                    "PAD %u AXIS %u = %d",
                    (unsigned) Event.device,
                    Event.code,
                    Event.value);
            }
        }
        else if (Event.type == InputButtonDown)
        {
            m_Logger.Write(
                FromKernel,
                LogNotice,
                "PAD %u BUTTON DOWN = 0x%X",
                (unsigned) Event.device,
                Event.code);
        }

        if (m_Menu.HandleEvent(&Event))
        {
            m_Menu.Render(m_Screen);
            RenderDiagnostics();
        }
    }
}
