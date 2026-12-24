#ifndef _arcadeos_configmanager_h
#define _arcadeos_configmanager_h

#include <circle/types.h>

#include "audio/audiomanager.h"
#include "video/video_blit.h"

struct TArcadeConfig
{
    TAudioOutput AudioOutput;
    boolean bAudioMuted;
    boolean bSwapRB;
    TVideoFilter VideoFilter;
};

class CConfigManager
{
public:
    static void SetDefaults(TArcadeConfig *pConfig);
    static boolean Load(TArcadeConfig *pConfig, const char *pPath = "SD:/arcadeos.cfg");
    static boolean Save(const TArcadeConfig *pConfig, const char *pPath = "SD:/arcadeos.cfg");
};

#endif
