# One lock around the payload SDK's kernel read/write calls (sdk/runtime/kwrap.c). Apps get this from app.mk. A plain
# payload that reads or writes the game from more than one thread includes this file, adds the two variables to its
# link line and calls kwrap_enable() first thing in main:
#   include path/to/FruitBasket/sdk/kwrap.mk
#   $(CC) ... $(FB_KWRAP_SRC) $(FB_KWRAP_LDFLAGS) -lpthread
FB_KWRAP_SRC := $(patsubst %/,%,$(dir $(lastword $(MAKEFILE_LIST))))/runtime/kwrap.c
FB_KWRAP_FNS := kernel_copyin kernel_copyout kernel_proc_copyin kernel_proc_copyout kernel_getlong kernel_get_proc \
                kernel_get_vmem_protection kernel_set_vmem_protection
FB_KWRAP_LDFLAGS := $(foreach f,$(FB_KWRAP_FNS),-Wl,--wrap=$(f))
