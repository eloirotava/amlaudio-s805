// SPDX-License-Identifier: GPL-2.0
/*
 * amlaudiow: registradores, IRQs e timers do 3.10 no 7.2.
 *
 * Registradores: o mach/io.h do vendor (intocado) usa a janela virtual fixa
 * do 3.10 (IO_REGS_BASE = 0xFE000000). Cada sub-janela e mapeada aqui com
 * ioremap, e aw_raw_readl/writel traduzem os enderecos dessa janela.
 */
#include <linux/io.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_irq.h>
#include <linux/irq.h>
#include <linux/irqdomain.h>
#include <linux/slab.h>
#include <linux/timer.h>
#include <linux/string.h>

#define AW_FAKE_BASE	0xFE000000UL
#define AW_FAKE_SIZE	0x00800000UL

/* sub-janelas do mach/io.h do 3.10 (Meson8b) e seus enderecos fisicos */
static const struct { unsigned long virt, size; phys_addr_t phys; } aw_win[] = {
	{ 0xFE008000, 0x008000, 0xC8000000 },	/* IO_MMC_BUS_BASE (DMC, canvas) */
	{ 0xFE0D0000, 0x008000, 0xDA000000 },	/* IO_SECBUS_BASE */
	{ 0xFE100000, 0x100000, 0xC1100000 },	/* IO_CBUS_BASE */
	{ 0xFE200000, 0x100000, 0xC1300000 },	/* IO_AXI_BUS_BASE */
	{ 0xFE400000, 0x200000, 0xD0000000 },	/* IO_APB_BUS_BASE (DOS, VPU) */
	{ 0xFE600000, 0x100000, 0xC8100000 },	/* IO_AOBUS_BASE */
};
static void __iomem *aw_map[ARRAY_SIZE(aw_win)];

int aw_io_init(void)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(aw_win); i++) {
		aw_map[i] = ioremap(aw_win[i].phys, aw_win[i].size);
		if (!aw_map[i]) {
			pr_err("amlaudiow: ioremap %pa failed\n", &aw_win[i].phys);
			return -ENOMEM;
		}
	}
	return 0;
}

void aw_io_exit(void)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(aw_win); i++)
		if (aw_map[i])
			iounmap(aw_map[i]);
}

static void __iomem *aw_traduz(const volatile void __iomem *a)
{
	unsigned long v = (unsigned long)a;
	int i;

	if (v - AW_FAKE_BASE >= AW_FAKE_SIZE)
		return (void __iomem *)a;
	for (i = 0; i < ARRAY_SIZE(aw_win); i++)
		if (v - aw_win[i].virt < aw_win[i].size && aw_map[i])
			return aw_map[i] + (v - aw_win[i].virt);
	pr_err_ratelimited("amlaudiow: endereco %08lx fora das janelas\n", v);
	WARN_ON_ONCE(1);
	return NULL;
}

u32 aw_raw_readl(const volatile void __iomem *a)
{
	void __iomem *p = aw_traduz(a);
	return p ? __raw_readl(p) : 0;
}
EXPORT_SYMBOL(aw_raw_readl);

void aw_raw_writel(u32 v, volatile void __iomem *a)
{
	void __iomem *p = aw_traduz(a);

	if (p)
		__raw_writel(v, p);
}
EXPORT_SYMBOL(aw_raw_writel);

/*
 * IRQs: no 3.10 o numero era fixo (AM_IRQ(spi) = spi + 32). Aqui mapeia o
 * SPI no GIC; borda de subida, como nos DTs da Amlogic para o vdec/parser.
 */
unsigned int aw_irq(unsigned int spi)
{
	struct device_node *gic = of_find_compatible_node(NULL, NULL, "arm,cortex-a9-gic");
	struct irq_fwspec fs = {
		.param_count = 3,
		.param = { 0 /* SPI */, spi, IRQ_TYPE_EDGE_RISING },
	};
	unsigned int virq;

	if (!gic)
		return 0;
	fs.fwnode = of_fwnode_handle(gic);
	virq = irq_create_fwspec_mapping(&fs);
	of_node_put(gic);
	return virq;
}

/*
 * setup_timer(t, fn, data) do 3.10: o 7.2 chama fn(struct timer_list *).
 * Guarda fn/data por timer e chama pelo trampolim.
 */
struct aw_tm { struct timer_list *t; void (*fn)(unsigned long); unsigned long data; };
static struct aw_tm aw_tms[16];
static DEFINE_SPINLOCK(aw_tm_lock);

static void aw_tm_tramp(struct timer_list *t)
{
	int i;

	for (i = 0; i < ARRAY_SIZE(aw_tms); i++)
		if (aw_tms[i].t == t) {
			aw_tms[i].fn(aw_tms[i].data);
			return;
		}
}

void aw_setup_timer(struct timer_list *t, void (*fn)(unsigned long), unsigned long data)
{
	unsigned long f;
	int i, livre = -1;

	spin_lock_irqsave(&aw_tm_lock, f);
	for (i = 0; i < ARRAY_SIZE(aw_tms); i++) {
		/*
		 * Mesmo timer, ou mesmo callback+dado: o aml_i2s aloca um prtd
		 * novo a cada open do mesmo substream e o antigo ja foi liberado
		 * no close. Sem reaproveitar, a tabela enche apos ~16 aberturas
		 * (Kodi) e o timer do ALSA fica sem callback (audio lento/mudo).
		 */
		if (aw_tms[i].t == t ||
		    (aw_tms[i].t && aw_tms[i].fn == fn && aw_tms[i].data == data)) {
			livre = i;
			break;
		}
		if (!aw_tms[i].t && livre < 0)
			livre = i;
	}
	if (livre >= 0)
		aw_tms[livre] = (struct aw_tm){ t, fn, data };
	spin_unlock_irqrestore(&aw_tm_lock, f);
	WARN_ON(livre < 0);
	timer_setup(t, aw_tm_tramp, 0);
}

/*
 * Timers do vendor no rmmod: no 3.10 os drivers eram embutidos e varios
 * exits nao cancelam timers que se rearmam (ex.: tsync_state_switch_timer).
 * Todo timer iniciado pelo vendor (init_timer/setup_timer) fica registrado e
 * o modulo os desliga (timer_shutdown_sync impede o rearme) antes dos exits.
 */
static struct timer_list *aw_todos[48];
static int aw_ntodos;

void aw_init_timer(struct timer_list *t)
{
	unsigned long f;
	int i;

	timer_setup(t, NULL, 0);
	spin_lock_irqsave(&aw_tm_lock, f);
	for (i = 0; i < aw_ntodos; i++)
		if (aw_todos[i] == t)
			break;
	if (i == aw_ntodos && aw_ntodos < ARRAY_SIZE(aw_todos))
		aw_todos[aw_ntodos++] = t;
	spin_unlock_irqrestore(&aw_tm_lock, f);
}

void aw_timers_shutdown(void)
{
	int i;

	/*
	 * So timers na memoria do proprio modulo (estaticos do vendor). Os de
	 * estruturas alocadas por abertura (prtd do aml_i2s) ja foram apagados
	 * e liberados no close: mexer neles no rmmod era use-after-free (oops
	 * em detach_if_pending).
	 */
	for (i = 0; i < aw_ntodos; i++)
		if (within_module((unsigned long)aw_todos[i], THIS_MODULE))
			timer_shutdown_sync(aw_todos[i]);
	for (i = 0; i < ARRAY_SIZE(aw_tms); i++)
		if (aw_tms[i].t && within_module((unsigned long)aw_tms[i].t, THIS_MODULE))
			timer_shutdown_sync(aw_tms[i].t);
	aw_ntodos = 0;
	memset(aw_tms, 0, sizeof(aw_tms));
}
