# amlaudiow — áudio I2S da Amlogic (LibreELEC 3.10) no Linux 7.2, S805

Wrap first: `vendor/` é o `sound/soc/aml/m8` do kernel 3.10 do LibreELEC
(dtechsrv/linux-amlogic 1be06c23) + headers de plataforma, intocados
(`vendor.sha256`). Saída: HDMI, pelo `hdmi-codec` do meson-drm.

- `compat/compat.h`: tipos do ASoC do 3.10 (snd_soc_platform, snd_pcm_ops com
  copy/silence em quadros, DAI com suspend/resume), timers, access_ok, clk_get_sys.
- `compat/aw_soc.c`: platform → snd_soc_component; ordem do 3.10 no open
  (startup da DAI antes do open da plataforma); placa aml-i2s-dai → hdmi-codec
  (no LE era o aml_m8.c com codec dummy); clocks do AIU presos no CCF;
  AIU_HDMI_CLK_DATA_CTRL = I2S.
- `compat/aw_io.c`: janela de registradores fixa do 3.10 (igual ao amvdecw).
- `patches/0001`: timer com dado (setup_timer), 1 linha no lugar de 3.
- power_gate.c do vendor compilado com nomes `aw_*` (convive com o amvdecw).

Uso: descarregar a placa mainline (`snd_soc_meson_gx_sound_card`,
`snd_soc_meson_aiu`) e `insmod amlaudiow.ko`. Placa `AMLHDMI`, `hw:0,0`.

Medido (06/12/2026): 48,5 k quadros/s, 0 underrun sozinho e junto com
H.264 1080p60 no amvdecw; rmmod/insmod repetível. (O aiu mainline picotava.)
