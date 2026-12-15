# Include after the payload's own build rules. Set PAYLOAD_ELF and PAYLOAD_JSON first.
# make release adds build/install-<payload filename>.elf; phoned manages its launch from app.json.
FB_PAYLOAD_SDK := $(patsubst %/,%,$(dir $(lastword $(MAKEFILE_LIST))))
FB_PAYLOAD_BUILD := build/installer
FB_PAYLOAD_NAME := $(basename $(notdir $(PAYLOAD_ELF)))
PS5_PAYLOAD_SDK ?= $(firstword $(wildcard $(HOME)/.local/opt/ps5-payload-sdk /opt/ps5-payload-sdk))
LLVM_CONFIG ?= $(shell command -v llvm-config 2>/dev/null)
export LLVM_CONFIG

release: build/install-$(FB_PAYLOAD_NAME).elf
$(FB_PAYLOAD_BUILD):
	mkdir -p $@
$(FB_PAYLOAD_BUILD)/app_gen.h: $(PAYLOAD_JSON) $(FB_PAYLOAD_SDK)/tools/payload.py | $(FB_PAYLOAD_BUILD)
	python3 $(FB_PAYLOAD_SDK)/tools/payload.py $@ $(PAYLOAD_JSON)
$(FB_PAYLOAD_BUILD)/install_gen.h: $(PAYLOAD_ELF) $(PAYLOAD_JSON) $(FB_PAYLOAD_SDK)/tools/embed.py $(FB_PAYLOAD_SDK)/tools/repo.py | $(FB_PAYLOAD_BUILD)
	python3 $(FB_PAYLOAD_SDK)/tools/embed.py --installer $@ APP_ELF=$(PAYLOAD_ELF) APP_JSON=$(PAYLOAD_JSON)
build/install-$(FB_PAYLOAD_NAME).elf: $(FB_PAYLOAD_BUILD)/app_gen.h $(FB_PAYLOAD_BUILD)/install_gen.h $(FB_PAYLOAD_SDK)/runtime/install.c $(FB_PAYLOAD_SDK)/runtime/fbnotify.h $(FB_PAYLOAD_SDK)/runtime/proto.h
	$(PS5_PAYLOAD_SDK)/bin/prospero-clang -target x86_64-sie-ps5 -Wl,--build-id=sha1 -O2 -Wall -I$(FB_PAYLOAD_SDK)/runtime -I$(FB_PAYLOAD_BUILD) -o $@ $(FB_PAYLOAD_SDK)/runtime/install.c -lSceNotification

.PHONY: release
