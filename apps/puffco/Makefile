APP := puffco
APP_SRCS := puffco_link.c ble/hci.c ble/hci_usb.c ble/gatt.c ble/smp.c ble/aes128.c lorax/lorax.c lorax/sha256.c
APP_CFLAGS := -Ible -Ilorax -I.
include ../../sdk/app.mk

# host tests: the whole Bluetooth stack against tests/sim.c (a fake controller + Peak Pro), on a PC
TEST_SRCS := puffco_link.c ble/hci.c ble/gatt.c ble/smp.c ble/aes128.c lorax/lorax.c lorax/sha256.c
test:
	cc -std=gnu11 -O1 -Wall -Ible -Ilorax -I. -Itests -o build/test_crypto tests/test_crypto.c ble/aes128.c ble/smp.c ble/hci.c tests/sim.c lorax/sha256.c
	cc -std=gnu11 -O1 -Wall -Ible -Ilorax -I. -Itests -o build/test_link tests/test_link.c tests/sim.c $(TEST_SRCS)
	./build/test_crypto && ./build/test_link 2>build/test_link.log
.PHONY: test
