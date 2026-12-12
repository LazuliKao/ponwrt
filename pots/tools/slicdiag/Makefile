obj-m := slicdiag.o

KDIR ?= /home/dev/kbuild/linux-6.18.60
ARCH ?= arm64
CROSS ?= aarch64-linux-gnu-

all:
	$(MAKE) -C $(KDIR) M=$(PWD) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS) modules

clean:
	$(MAKE) -C $(KDIR) M=$(PWD) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS) clean

install:
	install -m 644 slicdiag.ko /mnt/d/H3C/slicdiag/slicdiag.ko

.PHONY: all clean install