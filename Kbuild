# amlaudiow: sound/soc/aml/m8 do 3.10 do LibreELEC (intocado), num modulo,
# para Meson8b (S805): aml_i2s (DMA do AIU) + aml_i2s_dai + aml_audio_hw.
M8 := sound/soc/aml/m8
obj-m := amlaudiow.o
amlaudiow-y := $(M8)/aml_i2s.o $(M8)/aml_i2s_dai.o $(M8)/aml_audio_hw.o $(M8)/aml_notify.o $(M8)/aml_spdif_dai.o \
	compat/aw_soc.o compat/aw_io.o arch/arm/mach-meson8b/power_gate.o

ccflags-y := -I$(src)/compat/include -I$(src)/arch/arm/mach-meson8b/include \
	-I$(src)/arch/arm/plat-meson/include -I$(src)/include -I$(src)/$(M8)
ccflags-y += -include $(src)/compat/compat.h
ccflags-y += -DCONFIG_ARCH_MESON8B -DCONFIG_MESON_LEGACY_REGISTER_API=1 -DCONFIG_SND_AML_M8_SOC
ccflags-y += -Wno-error=incompatible-pointer-types -Wno-error=implicit-function-declaration \
	-Wno-error=int-conversion -Wno-error=implicit-int
CFLAGS_$(M8)/aml_i2s.o += -DAW_SUBINIT=aw_i2s
CFLAGS_$(M8)/aml_i2s_dai.o += -DAW_SUBINIT=aw_i2s_dai
CFLAGS_compat/aw_soc.o += -DAW_COMPAT_IMPL
CFLAGS_compat/aw_io.o += -DAW_COMPAT_IMPL
CFLAGS_$(M8)/aml_spdif_dai.o += -DAW_SUBINIT=aw_spdif -DAW_KEEP_PM
# power_gate.c do vendor tambem no amvdecw: nomes proprios para nao colidir
ccflags-y += -DGCLK_ref=aw_GCLK_ref -Dswitch_lcd_mod_gate=aw_switch_lcd_mod_gate -Dswitch_mod_gate_by_name=aw_switch_mod_gate_by_name -Dswitch_mod_gate_by_type=aw_switch_mod_gate_by_type -Dvideo_dac_disable=aw_video_dac_disable -Dvideo_dac_enable=aw_video_dac_enable -Dgate_lock=aw_gate_lock
# power_gate.c: so switch_mod_gate_*; o init dele nao e chamado
CFLAGS_arch/arm/mach-meson8b/power_gate.o += -DAW_SUBINIT=aw_pgate
