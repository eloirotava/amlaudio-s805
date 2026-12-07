#!/bin/sh
# GPU (Mali r7p0 vendor), video (amvdecw) e audio (amlaudiow), wrap first
D=/lib/modules/$(uname -r)/extra/vendorwrap
# lima (embutido) solta a GPU para o mali vendor
[ -e /sys/bus/platform/drivers/lima/d00c0000.gpu ] && echo d00c0000.gpu > /sys/bus/platform/drivers/lima/unbind
insmod $D/mali.ko
# o libmali abre /dev/dri/card0 fixo: aponta para o meson-drm
for c in /sys/class/drm/card[0-9]; do
  [ "$(basename $(readlink -f $c/device/driver))" = meson-drm ] && ln -sf $(basename $c) /dev/dri/card0
done
# V4L2 M2M do amvdecw (amv4l2w): framework do kernel antes do insmod
modprobe v4l2-mem2mem
modprobe videobuf2-dma-contig
insmod $D/amvdecw.ko
# audio: placa mainline fora (blacklist), aml_i2s vendor -> hdmi-codec
modprobe snd_soc_hdmi_codec
for i in $(seq 1 40); do [ -e /sys/bus/platform/drivers/hdmi-audio-codec/hdmi-audio-codec.0.auto ] && break; sleep 0.25; done
insmod $D/amlaudiow.ko
exit 0
