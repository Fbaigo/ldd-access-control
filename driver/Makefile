obj-m := bb_module.o
CFLAGS_bb_module.o := -std=gnu99 -Wno-declaration-after-statement

KERNELDIR ?= /lib/modules/$(shell uname -r)/build
PWD := $(shell pwd)

default:
	$(MAKE) -C $(KERNELDIR) M=$(PWD) modules

clean:
	$(MAKE) -C $(KERNELDIR) M=$(PWD) clean
