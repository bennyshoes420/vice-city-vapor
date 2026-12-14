# Shared build for a phone app. An app's Makefile sets APP (output name) and includes this file:
#   APP := hello
#   include ../../sdk/app.mk
# Inputs: layout.py (screen, events, name, icon), app.c (+ APP_SRCS). Output: build/$(APP).elf (needs the host, phoned,
# running on the console: sdk/Makefile); make release: build/install-$(APP).elf, which installs the app into
# /data/fruitbasket/apps/<slug>/ and starts it. Needs: python3 (numpy, Pillow) and the PS5 payload SDK.
SDK_DIR := $(patsubst %/,%,$(dir $(lastword $(MAKEFILE_LIST))))
RT      := $(SDK_DIR)/runtime
B       := build

# PS5 payload SDK: $(PS5_PAYLOAD_SDK), else the first of these that exists
PS5_PAYLOAD_SDK ?= $(firstword $(wildcard $(HOME)/.local/opt/ps5-payload-sdk /opt/ps5-payload-sdk))
ifeq ($(PS5_PAYLOAD_SDK),)
$(error PS5 payload SDK not found: set PS5_PAYLOAD_SDK (https://github.com/ps5-payload-dev/sdk))
endif
# the SDK runs the host's clang/lld through llvm-config; prefer the unversioned (main) LLVM, which has its lld
LLVM_CONFIG ?= $(shell command -v llvm-config 2>/dev/null)
export LLVM_CONFIG

CC      := $(PS5_PAYLOAD_SDK)/bin/prospero-clang
APP_CFLAGS ?=
CFLAGS  := -target x86_64-sie-ps5 -Wl,--build-id=sha1 -O2 -Wall -Wno-unused-function -I$(RT) -I$(B) $(APP_CFLAGS)
APP_SRCS ?=
APP_LIBS ?=
LAYOUT_DEPS := $(wildcard $(SDK_DIR)/layout/phonekit/*.py)
include $(SDK_DIR)/kwrap.mk   # every kernel_* call in the app behind one lock (kwrap.c: the primitive isn't thread-safe)

all: $(B)/$(APP).elf

$(B)/$(APP).elf: app.c $(APP_SRCS) $(RT)/client.c $(RT)/text_input.h $(RT)/fbcode.h $(RT)/fbnotify.h $(RT)/fblog.h $(RT)/phone.h $(RT)/proto.h $(RT)/audio_proto.h $(RT)/pad_input.h $(RT)/fbgame.h $(FB_KWRAP_SRC) $(B)/screen.h $(B)/app_gen.h $(B)/pictures.h
	$(CC) $(CFLAGS) -o $@ $(RT)/client.c $(FB_KWRAP_SRC) app.c $(APP_SRCS) $(APP_LIBS) $(FB_KWRAP_LDFLAGS) -lSceSystemService -lSceUserService -lpthread

$(B)/screen.h $(B)/app_gen.h $(B)/pictures.h $(B)/app.json &: layout.py $(LAYOUT_DEPS) $(RT)/proto.h
	python3 layout.py $(B)

# installer: the app's payload + app.json + optional icon, also readable by repo.py. INCLUDE_ELF + INCLUDE_JSON: a
# payload the app needs (its ELF and its app.json, "kind": "payload"), carried in the same installer and installed with it
INCLUDE_ELF ?=
INCLUDE_JSON ?=
release: $(B)/install-$(APP).elf
$(B)/install_gen.h: $(B)/$(APP).elf $(B)/app.json $(INCLUDE_ELF) $(INCLUDE_JSON) $(SDK_DIR)/tools/embed.py $(SDK_DIR)/tools/repo.py FORCE
	python3 $(SDK_DIR)/tools/embed.py --installer $@ APP_ELF=$(B)/$(APP).elf APP_JSON=$(B)/app.json $(if $(wildcard $(B)/icon.bc7),APP_ICON=$(B)/icon.bc7) $(if $(INCLUDE_ELF),INC_ELF=$(INCLUDE_ELF) INC_JSON=$(INCLUDE_JSON))
$(B)/inc_gen.h: $(INCLUDE_JSON) $(SDK_DIR)/tools/payload.py FORCE
	python3 $(SDK_DIR)/tools/payload.py --prefix INC $@ $(INCLUDE_JSON)
$(B)/install-$(APP).elf: $(RT)/install.c $(RT)/fbnotify.h $(RT)/proto.h $(B)/app_gen.h $(B)/install_gen.h $(B)/inc_gen.h
	$(CC) $(CFLAGS) -o $@ $(RT)/install.c -lkernel_sys

# send to the console's ELF loader: make send PS5=192.168.1.x
PS5 ?=
send: $(B)/$(APP).elf
	@test -n "$(PS5)" || { echo "set PS5=<console ip>"; exit 1; }
	python3 $(SDK_DIR)/tools/send.py $(PS5) $<

clean:
	rm -rf $(B)

FORCE:
.PHONY: all release send clean FORCE
