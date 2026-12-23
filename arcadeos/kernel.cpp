#include "kernel.h"

#include <circle/string.h>
#include <circle/util.h>
#include <assert.h>

static const char FromKernel[] = "ArcadeOS";

CKernel *CKernel::s_pThis = 0;

CKernel::CKernel(void)
:
    m_Screen(m_Options.GetWidth(), m_Options.GetHeight()),
    m_Timer(&m_Interrupt),
    m_Logger(m_Options.GetLogLevel(), &m_Timer),
    m_USBHCI(&m_Interrupt, &m_Timer, TRUE),
    m_pKeyboard(0),
    m_ShutdownMode(ShutdownNone)
{
    s_pThis = this;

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
        bOK = m_Serial.Initialize(115200);

    if (bOK)
    {
        CDevice *pTarget =
            m_DeviceNameService.GetDevice(
                m_Options.GetLogDevice(), FALSE);

        if (pTarget == 0)
            pTarget = &m_Screen;

        bOK = m_Logger.Initialize(pTarget);
    }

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
    m_Logger.Write(
        FromKernel,
        LogNotice,
        "ArcadeOS started successfully");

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

void CKernel::ProcessInputEvents(void)
{
    TInputEvent Event;

    while (m_InputManager.GetNextEvent(&Event))
    {
        if (m_Menu.HandleEvent(&Event))
        {
            m_Menu.Render(m_Screen);
        }
    }
}
