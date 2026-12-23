#ifndef _kernel_h
#define _kernel_h

#include <circle/actled.h>
#include <circle/koptions.h>
#include <circle/devicenameservice.h>
#include <circle/screen.h>
#include <circle/serial.h>
#include <circle/exceptionhandler.h>
#include <circle/interrupt.h>
#include <circle/timer.h>
#include <circle/logger.h>
#include <circle/nulldevice.h>
#include <circle/usb/usbhcidevice.h>
#include <circle/usb/usbkeyboard.h>
#include <circle/usb/usbgamepad.h>
#include <circle/types.h>
#include <SDCard/emmc.h>
#include <fatfs/ff.h>

#include "input/inputmanager.h"
#include "menu/menumanager.h"
#include "zipreader.h"

#define MAX_GAMEPADS 2

enum TShutdownMode
{
    ShutdownNone,
    ShutdownHalt,
    ShutdownReboot
};

class CKernel
{
public:
    CKernel(void);
    ~CKernel(void);

    boolean Initialize(void);
    TShutdownMode Run(void);

private:
    static void KeyboardRawHandler(
        unsigned char ucModifiers,
        const unsigned char RawKeys[6],
        void *pArg);

    static void ShutdownHandler(void);

    static void KeyboardRemovedHandler(
        CDevice *pDevice,
        void *pContext);

    static void GamePadStatusHandler(
        unsigned nDeviceIndex,
        const TGamePadState *pState);

    static void GamePadRemovedHandler(
        CDevice *pDevice,
        void *pContext);

    struct TDiagnosticLine
    {
        TLogSeverity Severity;
        char Source[LOG_MAX_SOURCE];
        char Message[LOG_MAX_MESSAGE];
    };

    void ProcessInputEvents(void);
    boolean UpdateDiagnostics(void);
    void RenderDiagnostics(void);
    void ListRootDirectory(void);
    void ScanDirectory(
        const char *pPath,
        unsigned nDepth,
        unsigned *pTotal,
        unsigned *pDirectories,
        unsigned *pZipFiles,
        unsigned *pDisplayed,
        unsigned nMaxVisible);

private:
    // Não alterar a ordem dos membros do Circle.
    CActLED m_ActLED;
    CKernelOptions m_Options;
    CDeviceNameService m_DeviceNameService;
    CScreenDevice m_Screen;
    CSerialDevice m_Serial;
    CExceptionHandler m_ExceptionHandler;
    CInterruptSystem m_Interrupt;
    CTimer m_Timer;
    CLogger m_Logger;
    CNullDevice m_NullDevice;
    CUSBHCIDevice m_USBHCI;
    CEMMCDevice m_EMMC;
    FATFS m_FileSystem;

    CUSBKeyboardDevice * volatile m_pKeyboard;

    CUSBGamePadDevice * volatile m_pGamePad[MAX_GAMEPADS];

    CInputManager m_InputManager;

    CMenuManager m_Menu;

    TDiagnosticLine m_DiagnosticLines[5];
    unsigned m_nDiagnosticCount;
    boolean m_bZipInspected;
    boolean m_bZipValid;
    unsigned m_nZipEntries;



    volatile TShutdownMode m_ShutdownMode;

    static CKernel *s_pThis;
};

#endif
