# The phone host (phoned): the resident payload that hooks the game and hosts the apps. Build: make; send once per boot
# (before or while the game runs): make send PS5=<console ip>. Then start apps (apps/*: make send) at any time.
# Needs: python3, nasm and the PS5 payload SDK. No game files: make check (maintainers) tests against them.
SDK_DIR := .
RT      := runtime
B       := build

PS5_PAYLOAD_SDK ?= $(firstword $(wildcard $(HOME)/.local/opt/ps5-payload-sdk /opt/ps5-payload-sdk))
ifeq ($(PS5_PAYLOAD_SDK),)
$(error PS5 payload SDK not found: set PS5_PAYLOAD_SDK (https://github.com/ps5-payload-dev/sdk))
endif
LLVM_CONFIG ?= $(shell command -v llvm-config 2>/dev/null)
export LLVM_CONFIG

CC      := $(PS5_PAYLOAD_SDK)/bin/prospero-clang
CFLAGS  := -target x86_64-sie-ps5 -Wl,--build-id=sha1 -O2 -Wall -Wno-unused-function -I$(RT) -I$(B)
LAYOUT_DEPS := $(wildcard layout/phonekit/*.py)

all: $(B)/phoned.elf $(B)/audiod.elf

# audiod: app audio's mixer, a resident payload started at boot; it starts the speaker service (audiod/service.c, its
# own ELF run inside SceShellUI, linked in by blob.S) while no game runs
$(B)/spk_service.elf: audiod/service.c audiod/mix.h audiod/spk_proto.h
	@mkdir -p $(B)
	$(CC) $(CFLAGS) -o $@ audiod/service.c -lSceAudioOut -lSceUserService

$(B)/audiod.elf: audiod/audiod.c audiod/audio_out.c audiod/inject.c audiod/blob.S audiod/inject.h audiod/spk_proto.h audiod/audio_out.h $(RT)/audio_proto.h $(RT)/phone.h $(RT)/proto.h $(B)/spk_service.elf
	@mkdir -p $(B)
	$(CC) $(CFLAGS) -DSPK_ELF='"$(B)/spk_service.elf"' -o $@ $(filter %.c %.S,$^) -lkernel_sys

# its version: FB_VERSION (proto.h) - build/phoned.version, the repo's "phoned" package; a newer installed one takes over
# from an older running one. A test build keeps the version: one of the same version takes over by its build stamp
# (FB_STAMP, the newest input's time), so the version shown is never a timestamp
FB_VER := $(shell sed -n 's/^\#define FB_VERSION *"\([^"]*\)".*/\1/p' $(RT)/proto.h $(RT)/audio_proto.h)
$(B)/phoned.elf: $(RT)/host.c $(RT)/fbnotify.h $(RT)/fblog.h $(RT)/audio_settings.h $(RT)/audio_proto.h $(RT)/owntex.c $(RT)/edit.c $(RT)/proto.h $(RT)/fbutil.h $(RT)/sha256.h $(RT)/copy_bounds.h $(RT)/foreground_pad.h $(RT)/home_pages.h $(RT)/fbgame.h $(B)/files.h $(B)/caves.h $(B)/store.h $(B)/gamesyms.h
	$(eval PV := $(FB_VER))
	$(CC) $(CFLAGS) -DPHONED_VERSION='"$(PV)"' -DFB_STAMP='"PHSTAMP:$(shell cat $^ | sha1sum | cut -c1-16):$(shell stat -c %Y $^ | sort -n | tail -1)"' -o $@ $(RT)/host.c -lkernel_sys -lpthread
	echo $(PV) > $(B)/phoned.version

# the game address tables (game/<version>.txt), checked by phoned for apps (phone_sym): docs/internals.md
$(B)/gamesyms.h: $(wildcard game/*.txt) tools/gametable.py
	@mkdir -p $(B)
	python3 tools/gametable.py check $(wildcard game/*.txt)
	python3 tools/gametable.py header $@ $(wildcard game/*.txt)

$(B)/files.h: $(LAYOUT_DEPS)
	python3 -c 'import sys; sys.path.insert(0, "layout"); from phonekit import framework; framework.build(sys.argv[1])' $(B)

# the FruitBasket app, built into phoned (phoned installs / repairs it)
STORE := ../apps/fruitbasket
$(B)/store.h: store-app $(B)/audiod.elf audiod/app.json
	@mkdir -p $(B)
	python3 tools/embed.py $@.new STORE_ELF=$(STORE)/build/fruitbasket.elf STORE_JSON=$(STORE)/build/app.json AUDIOD_ELF=$(B)/audiod.elf AUDIOD_JSON=audiod/app.json
	@cmp -s $@.new $@ && rm $@.new || mv $@.new $@
store-app:
	$(MAKE) -C $(STORE) B=build   # (its build/, also when this one's B is overridden: make aio)

# all-in-one: apps built into phoned, installed and started by it (tools/bundle.py, host.c bundle_ensure):
#   make B=build-aio BUNDLE="../apps/puffco"
BUNDLE ?=
ifneq ($(strip $(BUNDLE)),)
CFLAGS += -DFB_BUNDLE
$(B)/phoned.elf: $(B)/bundle.h
endif
$(B)/bundle.h: bundle-apps tools/bundle.py
	@mkdir -p $(B)
	python3 tools/bundle.py $@ $(BUNDLE)
bundle-apps:
	for a in $(BUNDLE); do $(MAKE) -C $$a B=build || exit 1; done

# maintainers: run the edit programs on the game's own files and check the needles (needs GTA6_UI_DIR)
check:
	@test -n "$(GTA6_UI_DIR)" || { echo "set GTA6_UI_DIR to the extracted UI files"; exit 1; }
	python3 -c 'import sys; sys.path.insert(0, "layout"); from phonekit import framework; framework.check(sys.argv[1])' $(B)

$(B)/caves.h: $(wildcard $(RT)/*.asm) $(RT)/spring.inc $(RT)/host.c $(RT)/mkcaves.py
	python3 $(RT)/mkcaves.py $(B)

PS5 ?=
send: $(B)/phoned.elf
	@test -n "$(PS5)" || { echo "set PS5=<console ip>"; exit 1; }
	python3 tools/send.py $(PS5) $<

clean:
	rm -rf $(B)

.PHONY: all send clean check store-app bundle-apps
