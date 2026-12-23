#ifndef _menumanager_h
#define _menumanager_h

#include <circle/types.h>
#include <circle/screen.h>

#include "../input/inputmanager.h"

enum TMenuPage
{
    MenuPageMain,
    MenuPageGames,
    MenuPageSettings,
    MenuPageAbout
};

class CMenuManager
{
public:
    CMenuManager(void);

    boolean HandleEvent(const TInputEvent *pEvent);
    void Render(CScreenDevice &Screen);

private:
    void MoveSelection(int nDirection);
    void ConfirmSelection(void);
    void GoBack(void);

private:
    TMenuPage m_Page;
    unsigned m_Selection;
};

#endif
