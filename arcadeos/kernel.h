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
#include <circle/usb/usbhcidevice.h>
#include <circle/usb/usbkeyboard.h>
#include <circle/usb/usbgamepad.h>
#include <circle/types.h>

#include "input/inputmanager.h"
#include "menu/menumanager.h"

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

    void ProcessInputEvents(void);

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
    CUSBHCIDevice m_USBHCI;

    CUSBKeyboardDevice * volatile m_pKeyboard;

    CUSBGamePadDevice * volatile m_pGamePad[MAX_GAMEPADS];

    CInputManager m_InputManager;

    CMenuManager m_Menu;

    volatile TShutdownMode m_ShutdownMode;

    static CKernel *s_pThis;
};

#endif
