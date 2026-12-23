#include "menumanager.h"
#include <string.h>

#include <circle/usb/usbgamepad.h>

CMenuManager::CMenuManager(void)
:
    m_Page(MenuPageMain),
    m_Selection(0)
{
}

void CMenuManager::MoveSelection(int nDirection)
{
    if (m_Page != MenuPageMain)
    {
        return;
    }

    if (nDirection < 0)
    {
        m_Selection = (m_Selection == 0) ? 2 : m_Selection - 1;
    }
    else
    {
        m_Selection = (m_Selection == 2) ? 0 : m_Selection + 1;
    }
}

void CMenuManager::ConfirmSelection(void)
{
    if (m_Page != MenuPageMain)
    {
        return;
    }

    switch (m_Selection)
    {
    case 0:
        m_Page = MenuPageGames;
        break;

    case 1:
        m_Page = MenuPageSettings;
        break;

    case 2:
        m_Page = MenuPageAbout;
        break;
    }
}

void CMenuManager::GoBack(void)
{
    if (m_Page != MenuPageMain)
    {
        m_Page = MenuPageMain;
    }
}

boolean CMenuManager::HandleEvent(const TInputEvent *pEvent)
{
    if (pEvent == 0)
    {
        return FALSE;
    }

    // Teclado USB: códigos HID.
    if (pEvent->type == InputKeyDown)
    {
        if (m_Page != MenuPageMain)
        {
            if (pEvent->code == 0x29)
            {
                GoBack();
                return TRUE;
            }

            return FALSE;
        }

        switch (pEvent->code)
        {
        case 0x52: // Seta para cima
            MoveSelection(-1);
            return TRUE;

        case 0x51: // Seta para baixo
            MoveSelection(1);
            return TRUE;

        case 0x28: // Enter
            ConfirmSelection();
            return TRUE;

        case 0x29: // Escape
            GoBack();
            return TRUE;
        }
    }

    // Direcional digital de gamepads genericos: eventos HAT.
    if (pEvent->type == InputHat)
    {
        if (m_Page != MenuPageMain)
        {
            return FALSE;
        }

        switch (pEvent->value)
        {
        case 0: // Cima
            MoveSelection(-1);
            return TRUE;

        case 4: // Baixo
            MoveSelection(1);
            return TRUE;

        default:
            break;
        }
    }

    // Gamepad generico: codigos de botoes identificados no controle.
    if (pEvent->type == InputButtonDown)
    {
        unsigned Button = pEvent->code;

        if (m_Page != MenuPageMain)
        {
            if (Button == 0x2 || Button == 0x400)
            {
                GoBack();
                return TRUE;
            }

            return FALSE;
        }

        if (Button == 0x1 || Button == 0x800)
        {
            ConfirmSelection();
            return TRUE;
        }

        if (Button == 0x2)
        {
            GoBack();
            return TRUE;
        }
    }

    return FALSE;
}

void CMenuManager::Render(CScreenDevice &Screen)
{
    static const char Header[] =
        "\033[H\033[J"
        "\n"
        "========================================\n"
        "               ARCADE OS                \n"
        "========================================\n"
        "\n";

    Screen.Write(Header, sizeof(Header) - 1);

    if (m_Page == MenuPageMain)
    {
        static const char Title[] =
            "              MENU PRINCIPAL            \n"
            "\n";

        Screen.Write(Title, sizeof(Title) - 1);

        static const char *Items[] =
        {
            "JOGOS",
            "CONFIGURACOES",
            "SOBRE"
        };

        for (unsigned i = 0; i < 3; i++)
        {
            const char *Prefix = (i == m_Selection) ? "       > " : "         ";

            Screen.Write(Prefix, 9);
            Screen.Write(Items[i], strlen(Items[i]));
            Screen.Write("\n", 1);
        }

        static const char Footer[] =
            "\n"
            "----------------------------------------\n"
            " SETAS / GAMEPAD: NAVEGAR               \n"
            " ENTER / A / CROSS: CONFIRMAR           \n"
            "----------------------------------------\n";

        Screen.Write(Footer, sizeof(Footer) - 1);
        return;
    }

    const char *PageTitle = "";
    const char *PageText = "";

    switch (m_Page)
    {
    case MenuPageGames:
        PageTitle = "                 JOGOS                  \n";
        PageText =
            "\n"
            " GERENCIADOR DE JOGOS                  \n"
            "\n"
            " O gerenciador de ROMs sera implementado.\n"
            "\n"
            " O sistema podera procurar jogos no SD  \n"
            " e em dispositivos USB.                 \n";
        break;

    case MenuPageSettings:
        PageTitle = "             CONFIGURACOES              \n";
        PageText =
            "\n"
            " CONFIGURACOES DO ARCADE OS             \n"
            "\n"
            " Opcoes de video, controles e sistema   \n"
            " serao implementadas nesta secao.       \n";
        break;

    case MenuPageAbout:
        PageTitle = "                  SOBRE                 \n";
        PageText =
            "\n"
            " ARCADE OS                              \n"
            " Sistema de arcade bare-metal           \n"
            " Raspberry Pi 3 Model B                 \n"
            "\n"
            " Desenvolvido sobre o Circle.           \n";
        break;

    default:
        return;
    }

    Screen.Write(PageTitle, strlen(PageTitle));
    Screen.Write(PageText, strlen(PageText));

    static const char Footer[] =
        "\n"
        "----------------------------------------\n"
        " ESC / B / CIRCLE: VOLTAR               \n"
        "----------------------------------------\n";

    Screen.Write(Footer, sizeof(Footer) - 1);
}
