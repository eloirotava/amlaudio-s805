#!/bin/sh
# instala.sh (no S805, como root, a partir desta pasta): usuario tv com login
# automatico no Xfce e icones de Kodi/RetroArch em tela cheia acelerada.
set -e
U=tv
id $U >/dev/null 2>&1 || useradd -m -s /bin/bash -G video,audio,input,render $U
usermod -aG video,audio,input,render $U
install -m 755 tela-cheia /usr/local/sbin/tela-cheia
install -m 644 70-vendorwrap.rules /etc/udev/rules.d/70-vendorwrap.rules
echo "$U ALL=(root) NOPASSWD: /usr/local/sbin/tela-cheia" > /etc/sudoers.d/tela-cheia
chmod 440 /etc/sudoers.d/tela-cheia
mkdir -p /etc/lightdm/lightdm.conf.d
printf '[Seat:*]\nautologin-user=%s\nautologin-session=xfce\n' $U > /etc/lightdm/lightdm.conf.d/50-tv.conf
H=$(getent passwd $U | cut -d: -f6)
D=$H/Desktop
mkdir -p "$D" "$H/.kodi/userdata"
install -m 755 kodi-tela-cheia.desktop "$D/kodi.desktop"
install -m 755 retroarch-tela-cheia.desktop "$D/retroarch.desktop"
mkdir -p "$H/.config/autostart"; install -m 644 tela-sempre-ligada.desktop "$H/.config/autostart/"
rm -f "$H/.kodi/userdata/playercorefactory.xml"	# Kodi decodifica sozinho (V4L2); vplay nao e mais player externo
[ -f "$H/.kodi/userdata/guisettings.xml" ] || install -m 644 guisettings.xml "$H/.kodi/userdata/guisettings.xml"
mkdir -p "$H/.config/retroarch"; [ -f "$H/.config/retroarch/retroarch.cfg" ] || install -m 644 retroarch.cfg "$H/.config/retroarch/retroarch.cfg"
chown -R $U:$U "$H"
# icones executaveis "confiaveis" no Xfce 4.20 (sem o aviso de lancador)
for f in "$D"/*.desktop; do
	runuser -u $U -- gio set "$f" metadata::xfce-exe-checksum "$(sha256sum "$f" | cut -d' ' -f1)" 2>/dev/null || true
done
udevadm control --reload
udevadm trigger; udevadm settle
systemctl set-default graphical.target
systemctl enable lightdm
echo ok
