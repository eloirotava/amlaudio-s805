# Sistema do S805 (Armbian 7.2.7) com os drivers vendor

Instalado na NAND em 06/12/2026:

- `/lib/modules/7.2.7-edge-meson/extra/vendorwrap/`: mali.ko (mali-utgard-wrapper
  r7p0), amvdecw.ko (amports-s805), amlaudiow.ko (este repo), mais o SDIO
  (amlsdio-wrapper, servico vendorwrap-sdio).
- `vendorwrap-media.service` -> `vendorwrap-media.sh`: solta o lima (embutido),
  carrega mali, liga /dev/dri/card0 -> meson-drm, amvdecw, hdmi-codec, amlaudiow.
- `/etc/modprobe.d/vendorwrap-media.conf`: placa de som mainline fora.
- `/usr/lib/arm-linux-gnueabihf/mali-vendor/`: libmali utgard-450 r7p0 GBM
  (Rockchip) com links EGL/GLES/GBM, libdrm.so.2 (Debian) e mesonfb.so.
- `mali-run PROGRAMA`: LD_LIBRARY_PATH + LD_PRELOAD=mesonfb.so +
  GLIBC_TUNABLES=glibc.rtld.execstack=2 (glibc 2.41 recusa o execstack do blob).
- `mesonfb.c`: o plano do Meson8b recusa XRGB8888; ADDFB2 XR24/XB24 vira AR24/AB24
  (mesma memoria) e o ADDFB legado 32/24 vira 32/32.

Desfazer: `systemctl disable vendorwrap-media` e apagar o .conf do modprobe.
