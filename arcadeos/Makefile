ifeq ($(MAME2003PLUS),1)

CIRCLE_STDLIB_HOME ?= ../../circle-stdlib
MAME2003PLUS_HOME  ?= ../../mame2003-plus-libretro
include $(CIRCLE_STDLIB_HOME)/Config.mk

GC_SECTIONS = 1
DEFINE += -DARCADEOS_HAS_MAME2003PLUS

OBJS = main.o \
       kernel.o \
       configmanager.o \
       metadata/gamedb.o \
       metadata/gamedb_data.o \
       input/inputmanager.o \
       menu/menumanager.o \
       audio/audiomanager.o \
       video/png_loader.o \
       video/ui_font_data.o \
       video/video_worker.o \
       retro/retro_host.o \
       retro/test_core.o \
       retro/mame2003plus_core.o \
       inflate.o \
       zipreader.o

LIBS = $(MAME2003PLUS_HOME)/mame2003_plus_libretro_arcadeos.a \
       $(CIRCLEHOME)/lib/sound/libsound.a \
       $(CIRCLE_STDLIB_LIBS)

ifeq ($(SELFTEST),1)
DEFINE += -DARCADEOS_SELFTEST
endif

include $(CIRCLEHOME)/Rules.mk

INCLUDE := $(CIRCLE_STDLIB_INCLUDES) $(INCLUDE)

else

CIRCLEHOME = ../circle

OBJS = main.o \
       kernel.o \
       configmanager.o \
       metadata/gamedb.o \
       metadata/gamedb_data.o \
       input/inputmanager.o \
       menu/menumanager.o \
       audio/audiomanager.o \
       video/png_loader.o \
       video/ui_font_data.o \
       video/video_worker.o \
       retro/retro_host.o \
       retro/test_core.o \
       inflate.o \
       zipreader.o

LIBS = $(CIRCLEHOME)/addon/fatfs/libfatfs.a \
       $(CIRCLEHOME)/addon/SDCard/libsdcard.a \
       $(CIRCLEHOME)/lib/sound/libsound.a \
       $(CIRCLEHOME)/lib/usb/libusb.a \
       $(CIRCLEHOME)/lib/input/libinput.a \
       $(CIRCLEHOME)/lib/fs/libfs.a \
       $(CIRCLEHOME)/lib/libcircle.a

ifeq ($(SELFTEST),1)
DEFINE += -DARCADEOS_SELFTEST
endif

include $(CIRCLEHOME)/Rules.mk

endif

-include $(DEPS)
