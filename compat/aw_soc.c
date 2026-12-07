// SPDX-License-Identifier: GPL-2.0
/*
 * amlaudiow: o ASoC do 3.10 sobre o do 7.2, e a placa.
 *
 *  - snd_soc_register_platform (3.10) -> um snd_soc_component cujas ops
 *    chamam as snd_pcm_ops do vendor (copy/silence convertidos de bytes +
 *    iov_iter para quadros + ponteiro de usuario, como no 3.10);
 *  - DAI do 3.10 (com suspend/resume) -> snd_soc_dai_driver do 7.2;
 *  - placa: no LibreELEC era o aml_m8.c (codec dummy; o HDMI TX da Amlogic
 *    pegava o I2S sozinho). Aqui o HDMI e do meson-drm, que publica um
 *    hdmi-codec: a placa liga aml-i2s-dai -> hdmi-audio-codec (i2s-hifi);
 *  - clocks do AIU: ligados pelo CCF (no 7.2 ele desligaria o que ninguem
 *    usa); o vendor programa o resto (MPLL, divisores) nos registradores.
 */
#define AW_COMPAT_IMPL
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/clk.h>
#include <linux/io.h>
#include <linux/uio.h>
#include <linux/slab.h>
#include <linux/dma-mapping.h>
#include <sound/soc.h>
#include <sound/pcm.h>
#include "compat.h"

/* tipos do 3.10 (iguais aos de compat.h, que aqui nao entram) */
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
struct snd_soc_platform_driver {
	const struct aw_pcm_ops310 *ops;
	int (*pcm_new)(struct snd_soc_pcm_runtime *rtd);
	void (*pcm_free)(struct snd_pcm *pcm);
	int (*suspend)(struct snd_soc_dai *dai);
	int (*resume)(struct snd_soc_dai *dai);
};
struct aw_dai_driver310 {
	const char *name;
	unsigned int id;
	int (*suspend)(struct snd_soc_dai *dai);
	int (*resume)(struct snd_soc_dai *dai);
	struct snd_soc_pcm_stream capture;
	struct snd_soc_pcm_stream playback;
	const struct snd_soc_dai_ops *ops;
};

int aw_io_init(void);
void aw_io_exit(void);
void aw_timers_shutdown(void);
int aw_i2s_init(void);		/* aml_i2s.c (module_init renomeado) */
void aw_i2s_exit(void);
int aw_i2s_dai_init(void);	/* aml_i2s_dai.c */
void aw_i2s_dai_exit(void);

/* simbolos que no 3.10 vinham de outros drivers (power_gate, amaudio2) */
int amaudio2_enable;

/* clk81 = pclk do AIU (o AIU fica no barramento do clk81) */
struct clk *aw_clk_get_sys(const char *dev_id, const char *con_id)
{
	struct device_node *np = of_find_compatible_node(NULL, NULL, "amlogic,aiu-meson8b");
	struct clk *c = ERR_PTR(-ENOENT);

	if (np && con_id && !strcmp(con_id, "clk81"))
		c = of_clk_get_by_name(np, "pclk");
	of_node_put(np);
	if (IS_ERR(c))
		pr_warn("amlaudiow: clk_get_sys(%s) has no equivalent\n", con_id ? con_id : "?");
	return c;
}

/* ---- platform (3.10) -> component (7.2) ---- */
static const struct snd_soc_platform_driver *aw_pd;

#define AW_OP(nome, ...) (aw_pd->ops->nome ? aw_pd->ops->nome(__VA_ARGS__) : 0)

/*
 * Ordem do 3.10 (soc_pcm_open): startup da DAI da CPU antes do open da
 * plataforma. O aml_i2s_open usa o runtime->private_data que o startup da
 * aml-i2s-dai cria; no 7.2 os componentes abrem primeiro. O startup do vendor
 * e idempotente (o 7.2 chama de novo logo depois).
 */
static int aw_open(struct snd_soc_component *c, struct snd_pcm_substream *s)
{
	struct snd_soc_pcm_runtime *rtd = snd_soc_substream_to_rtd(s);
	struct snd_soc_dai *cpu = snd_soc_rtd_to_cpu(rtd, 0);
	int r;

	if (cpu && cpu->driver->ops && cpu->driver->ops->startup) {
		r = cpu->driver->ops->startup(s, cpu);

		if (r)
			return r;
	}
	r = AW_OP(open, s);
	/*
	 * So S16_LE na reproducao: o aml_i2s_copy_playback do vendor so escreve
	 * S24 no anel se a global I2S_MODE for PCM24, mas audio_set_i2s_mode()
	 * nunca a atualiza (fica PCM16): S24 vira silencio. (Kodi pedia S24.)
	 * O open do vendor devolve 1 (sucesso); o ASoC so trata < 0 como erro.
	 */
	if (r >= 0 && s->stream == SNDRV_PCM_STREAM_PLAYBACK) {
		int v = r;

		r = snd_pcm_hw_constraint_mask64(s->runtime, SNDRV_PCM_HW_PARAM_FORMAT,
						 SNDRV_PCM_FMTBIT_S16_LE);
		/*
		 * Periodo minimo 10 ms: o ponteiro do aml_i2s anda por timer de
		 * jiffies; com periodo de 2,7 ms (Kodi: 128 quadros) e inicio com
		 * um so periodo no anel, entra em XRUN sem fim (aplay -R reproduz).
		 */
		if (r >= 0)
			r = snd_pcm_hw_constraint_minmax(s->runtime,
							 SNDRV_PCM_HW_PARAM_PERIOD_TIME,
							 10000, UINT_MAX);
		pr_info_once("amlaudiow: reproducao so S16_LE, periodo >= 10 ms (open=%d, r=%d)\n", v, r);
	}
	return r < 0 ? r : 0;
}
static int aw_close(struct snd_soc_component *c, struct snd_pcm_substream *s)
{ return AW_OP(close, s); }
static int aw_hw_params(struct snd_soc_component *c, struct snd_pcm_substream *s,
			struct snd_pcm_hw_params *p)
{ return AW_OP(hw_params, s, p); }
static int aw_hw_free(struct snd_soc_component *c, struct snd_pcm_substream *s)
{ return AW_OP(hw_free, s); }
static int aw_prepare(struct snd_soc_component *c, struct snd_pcm_substream *s)
{ return AW_OP(prepare, s); }
static int aw_trigger(struct snd_soc_component *c, struct snd_pcm_substream *s, int cmd)
{ return AW_OP(trigger, s, cmd); }
static snd_pcm_uframes_t aw_pointer(struct snd_soc_component *c, struct snd_pcm_substream *s)
{ return aw_pd->ops->pointer(s); }

/* 7.2: bytes + iov_iter; 3.10: quadros + ponteiro de usuario */
static int aw_copy(struct snd_soc_component *c, struct snd_pcm_substream *s, int ch,
		   unsigned long pos, struct iov_iter *it, unsigned long bytes)
{
	struct snd_pcm_runtime *rt = s->runtime;

	if (!iter_is_ubuf(it)) {
		pr_warn_once("amlaudiow: copy from kernel buffer not supported\n");
		return -EFAULT;
	}
	return aw_pd->ops->copy(s, ch, bytes_to_frames(rt, pos),
				it->ubuf + it->iov_offset, bytes_to_frames(rt, bytes));
}

static int aw_silence(struct snd_soc_component *c, struct snd_pcm_substream *s, int ch,
		      unsigned long pos, unsigned long bytes)
{
	struct snd_pcm_runtime *rt = s->runtime;

	return aw_pd->ops->silence(s, ch, bytes_to_frames(rt, pos), bytes_to_frames(rt, bytes));
}

static int aw_pcm_new(struct snd_soc_component *c, struct snd_soc_pcm_runtime *rtd)
{ return aw_pd->pcm_new ? aw_pd->pcm_new(rtd) : 0; }
static void aw_pcm_free(struct snd_soc_component *c, struct snd_pcm *pcm)
{ if (aw_pd->pcm_free) aw_pd->pcm_free(pcm); }

static const struct snd_soc_component_driver aw_platform_cd = {
	.name		= "aml-i2s",
	/* referencia ao modulo so com o PCM aberto (a placa e do proprio modulo) */
	.module_get_upon_open = 1,
	.open		= aw_open,
	.close		= aw_close,
	.hw_params	= aw_hw_params,
	.hw_free	= aw_hw_free,
	.prepare	= aw_prepare,
	.trigger	= aw_trigger,
	.pointer	= aw_pointer,
	.copy		= aw_copy,
	
	.pcm_new	= aw_pcm_new,
	.pcm_free	= aw_pcm_free,
};

int aw_register_platform(struct device *dev, struct snd_soc_platform_driver *drv)
{
	aw_pd = drv;
	return snd_soc_register_component(dev, &aw_platform_cd, NULL, 0);
}

void aw_unregister_platform(struct device *dev)
{
	snd_soc_unregister_component(dev);
}

/* ---- DAI (3.10) -> snd_soc_dai_driver (7.2) ---- */
static struct snd_soc_dai_driver *aw_dais;
static struct snd_soc_component_driver aw_dai_cd;

int aw_register_component(struct device *dev, const struct snd_soc_component_driver *cd,
			  struct aw_dai_driver310 *d, int n)
{
	int i;

	aw_dais = kcalloc(n, sizeof(*aw_dais), GFP_KERNEL);
	if (!aw_dais)
		return -ENOMEM;
	for (i = 0; i < n; i++) {
		aw_dais[i].name = d[i].name;
		aw_dais[i].id = d[i].id;
		aw_dais[i].playback = d[i].playback;
		aw_dais[i].capture = d[i].capture;
		aw_dais[i].ops = d[i].ops;
	}
	aw_dai_cd = *cd;
	aw_dai_cd.module_get_upon_open = 1;
	return snd_soc_register_component(dev, &aw_dai_cd, aw_dais, n);
}

/* ---- placa: aml-i2s-dai -> hdmi-codec do meson-drm ---- */
static char aw_codec[64] = "hdmi-audio-codec.0.auto";
module_param_string(codec, aw_codec, sizeof(aw_codec), 0444);

SND_SOC_DAILINK_DEFS(aw_hdmi,
	DAILINK_COMP_ARRAY(COMP_CPU("aml-i2s-dai")),
	DAILINK_COMP_ARRAY(COMP_CODEC(NULL, "i2s-hifi")),
	DAILINK_COMP_ARRAY(COMP_PLATFORM("aml-i2s")));

static struct snd_soc_dai_link aw_link = {
	.name		= "HDMI",
	.stream_name	= "HDMI",
	.playback_only	= 1,
	SND_SOC_DAILINK_REG(aw_hdmi),
};

static struct snd_soc_card aw_card = {
	.name		= "AMLHDMI",
	.owner		= THIS_MODULE,
	.dai_link	= &aw_link,
	.num_links	= 1,
};

static struct platform_device *aw_pdev_i2s, *aw_pdev_dai, *aw_pdev_card;
static struct clk *aw_clks[16];
static int aw_nclks;

/* clocks do no do AIU (pclk, glue, i2s, mclk...): ligados enquanto o modulo vive */
static void aw_clocks_on(void)
{
	struct device_node *np = of_find_compatible_node(NULL, NULL, "amlogic,aiu-meson8b");
	int i;

	if (!np) {
		pr_warn("amlaudiow: no amlogic,aiu-meson8b node in DT\n");
		return;
	}
	for (i = 0; i < ARRAY_SIZE(aw_clks); i++) {
		struct clk *c = of_clk_get(np, i);

		if (IS_ERR(c))
			break;
		if (clk_prepare_enable(c)) {
			clk_put(c);
			continue;
		}
		aw_clks[aw_nclks++] = c;
	}
	of_node_put(np);
	pr_info("amlaudiow: %d AIU clocks enabled\n", aw_nclks);
}

static void aw_clocks_off(void)
{
	while (aw_nclks--) {
		clk_disable_unprepare(aw_clks[aw_nclks]);
		clk_put(aw_clks[aw_nclks]);
	}
	aw_nclks = 0;
}

/* AIU_HDMI_CLK_DATA_CTRL (cbus 0x152a): HDMI pega clock e dado do I2S
 * (no 3.10 quem escrevia era o hdmi_tx da Amlogic) */
static void aw_hdmi_src_i2s(void)
{
	void __iomem *r = ioremap(0xc1100000 + (0x152a << 2), 4);

	if (r) {
		writel((2 << 4) | (2 << 0), r);
		iounmap(r);
	}
}

static int __init aw_init(void)
{
	int ret;

	ret = aw_io_init();
	if (ret)
		return ret;
	aw_clocks_on();
	aw_hdmi_src_i2s();

	ret = aw_i2s_init();
	if (ret)
		goto e_io;
	ret = aw_i2s_dai_init();
	if (ret)
		goto e_i2s;

	aw_pdev_i2s = platform_device_register_simple("aml-i2s", -1, NULL, 0);
	aw_pdev_dai = platform_device_register_simple("aml-i2s-dai", -1, NULL, 0);
	if (IS_ERR(aw_pdev_i2s) || IS_ERR(aw_pdev_dai)) {
		ret = -ENODEV;
		goto e_dev;
	}
	dma_coerce_mask_and_coherent(&aw_pdev_i2s->dev, DMA_BIT_MASK(32));

	aw_pdev_card = platform_device_register_simple("amlaudiow-card", -1, NULL, 0);
	if (IS_ERR(aw_pdev_card)) {
		ret = PTR_ERR(aw_pdev_card);
		goto e_dev;
	}
	dma_coerce_mask_and_coherent(&aw_pdev_card->dev, DMA_BIT_MASK(32));
	aw_hdmi_codecs[0].name = aw_codec;
	aw_card.dev = &aw_pdev_card->dev;
	ret = snd_soc_register_card(&aw_card);
	if (ret) {
		pr_err("amlaudiow: card failed to register (%d); is codec %s present?\n", ret, aw_codec);
		goto e_card;
	}
	pr_info("amlaudiow: aml_i2s (LibreELEC 3.10) -> %s\n", aw_codec);
	return 0;

e_card:
	platform_device_unregister(aw_pdev_card);
e_dev:
	if (!IS_ERR_OR_NULL(aw_pdev_dai))
		platform_device_unregister(aw_pdev_dai);
	if (!IS_ERR_OR_NULL(aw_pdev_i2s))
		platform_device_unregister(aw_pdev_i2s);
	aw_i2s_dai_exit();
e_i2s:
	aw_i2s_exit();
e_io:
	aw_clocks_off();
	aw_io_exit();
	return ret;
}

static void __exit aw_exit(void)
{
	snd_soc_unregister_card(&aw_card);
	platform_device_unregister(aw_pdev_card);
	platform_device_unregister(aw_pdev_dai);
	platform_device_unregister(aw_pdev_i2s);
	aw_i2s_dai_exit();
	aw_i2s_exit();
	aw_timers_shutdown();
	kfree(aw_dais);
	aw_clocks_off();
	aw_io_exit();
}

module_init(aw_init);
module_exit(aw_exit);
MODULE_DESCRIPTION("Amlogic I2S audio (LibreELEC 3.10, untouched) on Linux 7.2, HDMI output");
MODULE_LICENSE("GPL");
