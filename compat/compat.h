/* SPDX-License-Identifier: GPL-2.0 */
/*
 * amlaudiow: incluido a forca em todo .c do vendor/ (sound/soc/aml/m8 do
 * kernel 3.10 do LibreELEC), para compilar no 7.2 sem editar a Amlogic.
 * Registradores e timers: mesma tecnica do amvdecw (compat/aw_io.c).
 * ASoC: o 3.10 tinha snd_soc_platform e snd_pcm_ops com copy/silence em
 * quadros e ponteiro de usuario; no 7.2 tudo e snd_soc_component e o copy
 * recebe iov_iter. Os tipos antigos sao recriados aqui (depois dos headers
 * reais) e compat/aw_soc.c registra o componente equivalente.
 */
#ifndef AMLAUDIOW_COMPAT_H
#define AMLAUDIOW_COMPAT_H
#ifndef AW_COMPAT_IMPL
#include <linux/version.h>
#include <linux/types.h>
#include <linux/kernel.h>
#include <linux/device.h>
#include <linux/init.h>
#include <linux/module.h>
#include <linux/platform_device.h>

/* varios module_init num .ko so (como no amvdecw) */
#ifdef AW_SUBINIT
#undef module_init
#undef module_exit
#define AW_CAT_(a, b)		a##b
#define AW_CAT(a, b)		AW_CAT_(a, b)
#define module_init(fn)		int AW_CAT(AW_SUBINIT, _init)(void); \
				int AW_CAT(AW_SUBINIT, _init)(void) { return fn(); }
#define module_exit(fn)		void AW_CAT(AW_SUBINIT, _exit)(void); \
				void AW_CAT(AW_SUBINIT, _exit)(void) { fn(); }
#undef arch_initcall
#define arch_initcall(fn)	module_init(fn)
#endif

/* 6.4: class_create perdeu o argumento owner */
#define class_create(owner, name)	(class_create)(name)

/* registradores: janela virtual fixa do 3.10 (mach/io.h) -> ioremap */
#include <linux/io.h>
u32 aw_raw_readl(const volatile void __iomem *a);
void aw_raw_writel(u32 v, volatile void __iomem *a);
#undef __raw_readl
#undef __raw_writel
#define __raw_readl(a)		aw_raw_readl(a)
#define __raw_writel(v, a)	aw_raw_writel(v, a)
#include <mach/io.h>
#include <mach/irqs.h>

/* timers do 3.10 (init_timer + .data) */
#include <linux/timer.h>
void aw_init_timer(struct timer_list *t);
#define init_timer(t)		aw_init_timer(t)
void aw_setup_timer(struct timer_list *t, void (*fn)(unsigned long), unsigned long data);
#define setup_timer(t, fn, d)	aw_setup_timer(t, fn, d)
#define del_timer_sync(t)	timer_delete_sync(t)
#define del_timer(t)		timer_delete(t)

/* 6.15: hrtimer_init saiu; o vendor poe .function depois do init */
#include <linux/hrtimer.h>
#define hrtimer_init(t, c, m)	hrtimer_setup(t, hrtimer_dummy_timeout, c, m)

/* clk_get_sys("clk81"): sem clkdev no 7.2; vem do DT (compat/aw_soc.c) */
#include <linux/clk.h>
struct clk *aw_clk_get_sys(const char *dev_id, const char *con_id);
#define clk_get_sys(d, c)	aw_clk_get_sys(d, c)

/* 5.0: access_ok perdeu o tipo; 4.x: strict_strtoul virou kstrtoul */
#include <linux/uaccess.h>
#undef access_ok
#define VERIFY_READ		0
#define VERIFY_WRITE		1
#define access_ok(t, a, s)	likely(__access_ok(a, s))
#define strict_strtoul		kstrtoul

/* sem suspend/resume (o 7.2 nao tem dai->runtime); o aml_spdif_dai.c so
 * compila com PM (nao tem o #else) e os dele nao usam nada do 3.10 */
#ifndef AW_KEEP_PM
#undef CONFIG_PM
#endif

/* ---- ALSA/ASoC: tipos do 3.10 ---- */
#include <sound/core.h>
#include <sound/pcm.h>
#include <sound/soc.h>
/* 5.x: provedor/consumidor de clock trocou de nome */
#define SND_SOC_DAIFMT_CBS_CFS	SND_SOC_DAIFMT_CBC_CFC
#define SND_SOC_DAIFMT_CBM_CFM	SND_SOC_DAIFMT_CBP_CFP

struct aw_pcm_ops310 {
	int (*open)(struct snd_pcm_substream *s);
	int (*close)(struct snd_pcm_substream *s);
	int (*ioctl)(struct snd_pcm_substream *s, unsigned int cmd, void *arg);
	int (*hw_params)(struct snd_pcm_substream *s, struct snd_pcm_hw_params *p);
	int (*hw_free)(struct snd_pcm_substream *s);
	int (*prepare)(struct snd_pcm_substream *s);
	int (*trigger)(struct snd_pcm_substream *s, int cmd);
	snd_pcm_uframes_t (*pointer)(struct snd_pcm_substream *s);
	int (*copy)(struct snd_pcm_substream *s, int channel, snd_pcm_uframes_t pos,
		    void __user *buf, snd_pcm_uframes_t count);
	int (*silence)(struct snd_pcm_substream *s, int channel,
		       snd_pcm_uframes_t pos, snd_pcm_uframes_t count);
	struct page *(*page)(struct snd_pcm_substream *s, unsigned long offset);
	int (*mmap)(struct snd_pcm_substream *s, struct vm_area_struct *vma);
	int (*ack)(struct snd_pcm_substream *s);
};
#define snd_pcm_ops		aw_pcm_ops310

struct snd_soc_platform_driver {
	const struct aw_pcm_ops310 *ops;
	int (*pcm_new)(struct snd_soc_pcm_runtime *rtd);
	void (*pcm_free)(struct snd_pcm *pcm);
	int (*suspend)(struct snd_soc_dai *dai);
	int (*resume)(struct snd_soc_dai *dai);
};
int aw_register_platform(struct device *dev, struct snd_soc_platform_driver *drv);
void aw_unregister_platform(struct device *dev);
#define snd_soc_register_platform	aw_register_platform
#define snd_soc_unregister_platform	aw_unregister_platform

/* DAI do 3.10: com suspend/resume (no 7.2 ficaram so no componente) */
struct aw_dai_driver310 {
	const char *name;
	unsigned int id;
	int (*suspend)(struct snd_soc_dai *dai);
	int (*resume)(struct snd_soc_dai *dai);
	struct snd_soc_pcm_stream capture;
	struct snd_soc_pcm_stream playback;
	const struct snd_soc_dai_ops *ops;
};
#define snd_soc_dai_driver	aw_dai_driver310
int aw_register_component(struct device *dev, const struct snd_soc_component_driver *cd,
			  struct aw_dai_driver310 *d, int n);
#define snd_soc_register_component(dev, cd, d, n) aw_register_component(dev, cd, d, n)

#endif /* AW_COMPAT_IMPL */
#endif /* AMLAUDIOW_COMPAT_H */
