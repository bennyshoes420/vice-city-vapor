APP := fruitbasket
APP_SRCS := net.c
APP_LIBS := -lSceNet -lSceSsl -lSceHttp -lpthread
include ../../sdk/app.mk
$(B)/$(APP).elf: $(RT)/audio_settings.h
# a build stamp (fbutil.h fb_stamp_time): phoned tells an older install of the same version from its built-in copy
STAMP_IN := app.c $(APP_SRCS) layout.py $(wildcard ../../sdk/runtime/*.c ../../sdk/runtime/*.h ../../sdk/layout/phonekit/*.py)
CFLAGS += -DFB_STAMP='"FBSTAMP:$(shell cat $(STAMP_IN) | sha1sum | cut -c1-16):$(shell stat -c %Y $(STAMP_IN) | sort -n | tail -1)"'
