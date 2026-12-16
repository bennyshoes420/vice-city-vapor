APP := puffco
APP_SRCS := puffco_link.c dial.c ble/hci.c ble/hci_usb.c ble/gatt.c ble/smp.c ble/aes128.c lorax/lorax.c lorax/sha256.c
# Home (page 0) is a live page: its picture slot 0 (PIC_DIAL) takes up to 30 frames a second from app_tick
APP_CFLAGS := -Ible -Ilorax -I. -DPHONE_LIVE_PAGE=0 -DPHONE_TICK_S=0.033
include ../../sdk/app.mk

# the idle screen's Peak Pro (dial.c): build/peak.h from art/peak.png and art/peak_light.png
$(B)/peak.h: art/peak.png art/peak_light.png art/peak_h.py
	mkdir -p $(B)
	python3 art/peak_h.py $@
$(B)/$(APP).elf: $(B)/peak.h dial.h

# host tests: the whole Bluetooth stack against tests/sim.c (a fake controller + Peak Pro), on a PC
TEST_SRCS := puffco_link.c ble/hci.c ble/gatt.c ble/smp.c ble/aes128.c lorax/lorax.c lorax/sha256.c
bt-test:
	mkdir -p build
	cc -std=gnu11 -O1 -Wall -Ible -Ilorax -I. -Itests -o build/test_crypto tests/test_crypto.c ble/aes128.c ble/smp.c ble/hci.c tests/sim.c lorax/sha256.c
	cc -std=gnu11 -O1 -Wall -Ible -Ilorax -I. -Itests -o build/test_link tests/test_link.c tests/sim.c $(TEST_SRCS)
	./build/test_crypto && ./build/test_link 2>build/test_link.log

# the dial's preview: build/dial-preview (writes raw frames; see tests/dial_preview.c)
dial-preview: $(B)/peak.h
	mkdir -p build
	cc -std=gnu11 -O2 -Wall -I. -I$(B) -o build/dial-preview tests/dial_preview.c dial.c -lm
.PHONY: bt-test dial-preview aio vcv
# the release's two ELFs under the project's name: build/install-vice-city-vapor.elf (the FruitBasket add-on: the
# SDK names it install-<slug>.elf, and the slug stays puffco) and build/Vice-City-Vapor-AIO.elf
vcv: release aio
	cp $(B)/install-$(APP).elf $(B)/install-vice-city-vapor.elf
	@ls -l $(B)/install-vice-city-vapor.elf $(B)/Vice-City-Vapor-AIO.elf

# all-in-one: build/Vice-City-Vapor-AIO.elf, one ELF to send with a payload loader, no FruitBasket install needed. It is
# FruitBasket's phone host (phoned: it hooks the game's phone) with this app built in and the FruitBasket app (store)
# left out, so only Puffco shows on the phone. It installs the app (when missing or older) and starts it.
SDKD := ../../sdk
# the console popups' name ("Vice City Vapor is ready - launch the game")
AIO_NAME := Vice City Vapor
AIO_CFLAGS := -target x86_64-sie-ps5 -Wl,--build-id=sha1 -O2 -Wall -Wno-unused-function -I$(SDKD)/runtime -I$(SDKD)/build -DFB_BUNDLE
AIO_CC = $(CC) $(AIO_CFLAGS) -DPHONED_VERSION='"'$$(cat $(SDKD)/build/phoned.version)'"' \
	  -DFB_STAMP='"PHSTAMP:'$$(cat $(B)/aio/host.c $(B)/aio/bundle.h | sha1sum | cut -c1-16)':'$$(date +%s)'"'
aio: $(B)/$(APP).elf $(B)/app.json
	$(MAKE) -C $(SDKD) build/phoned.elf
	python3 aio/aio.py $(SDKD) $(B)/aio .
	$(AIO_CC) -DFB_NO_STORE -DFB_NO_AUDIOD -DAIO_NAME='"$(AIO_NAME) '"$$(sed -n "s/^VERSION = '\(.*\)'/\1/p" layout.py)"'"' \
	  -DAIO_BUILT='" (built '"$$(cat $(B)/built.txt)"')"' -o $(B)/Vice-City-Vapor-AIO.elf $(B)/aio/host.c -lkernel_sys -lpthread
	@ls -l $(B)/Vice-City-Vapor-AIO.elf
