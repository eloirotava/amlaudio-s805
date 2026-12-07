# amlaudiow: audio I2S da Amlogic (sound/soc/aml/m8 do kernel 3.10 do
# LibreELEC, intocado) para Meson8b/S805 em kernel atual, saida HDMI.
#   make KDIR=/arvore/do/kernel ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf-
KDIR ?= /lib/modules/$(shell uname -r)/build
ARCH ?= arm
CROSS_COMPILE ?= arm-linux-gnueabihf-
BUILD := $(CURDIR)/build

all: modules

$(BUILD)/.stamp: $(shell find vendor compat patches -type f 2>/dev/null) Kbuild
	rm -rf ./build
	cp -a vendor ./build
	cp -a compat ./build/compat
	cp Kbuild ./build/Kbuild
	set -e; for p in $$(ls patches/*.patch 2>/dev/null | sort); do \
		echo "patch $$p"; patch -s -p1 -d ./build < $$p; done
	touch $@

modules: $(BUILD)/.stamp
	$(MAKE) -C $(KDIR) M=$(BUILD) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) modules

clean:
	rm -rf ./build

.PHONY: all modules clean
