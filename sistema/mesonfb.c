/*
 * mesonfb.so (LD_PRELOAD): o plano do meson-drm no Meson8b (S805) recusa
 * XRGB8888/XBGR8888 e aceita ARGB8888/ABGR8888, com a mesma memoria. GBM,
 * Kodi, RetroArch e X pedem o formato X; aqui o ADDFB2 (e o ADDFB legado
 * 32 bpp / profundidade 24) e trocado para o formato A equivalente.
 * O GETPLANE tambem anuncia XR24 onde ha AR24: o Kodi 21 so aceita plano de
 * interface com XRGB8888 (sem ele, FindPlanes acessa ponteiro nulo).
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdarg.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <sys/ioctl.h>
#include <drm/drm.h>
#include <drm/drm_mode.h>

#define FCC(a, b, c, d) ((uint32_t)(a) | (uint32_t)(b) << 8 | (uint32_t)(c) << 16 | (uint32_t)(d) << 24)

static int (*real_ioctl)(int, unsigned long, ...);

int ioctl(int fd, unsigned long req, ...)
{
	va_list ap;
	void *arg;

	va_start(ap, req);
	arg = va_arg(ap, void *);
	va_end(ap);
	if (!real_ioctl)
		real_ioctl = (int (*)(int, unsigned long, ...))dlsym(RTLD_NEXT, "ioctl");

	if (req == DRM_IOCTL_MODE_ADDFB2 && arg) {
		struct drm_mode_fb_cmd2 *f = arg;

		if (f->pixel_format == FCC('X', 'R', '2', '4'))
			f->pixel_format = FCC('A', 'R', '2', '4');
		else if (f->pixel_format == FCC('X', 'B', '2', '4'))
			f->pixel_format = FCC('A', 'B', '2', '4');
	} else if (req == DRM_IOCTL_MODE_ADDFB && arg) {
		struct drm_mode_fb_cmd *f = arg;

		if (f->bpp == 32 && f->depth == 24)
			f->depth = 32;
	}
	if (req == DRM_IOCTL_MODE_GETPLANE && arg) {
		struct drm_mode_get_plane *g = arg;
		uint32_t cap = g->count_format_types, n, i, ar = 0, xr = 0;
		uint32_t *f = (uint32_t *)(uintptr_t)g->format_type_ptr;
		int r = real_ioctl(fd, req, arg);

		if (r)
			return r;
		n = g->count_format_types;
		if (cap >= n && f) {
			for (i = 0; i < n; i++) {
				ar |= f[i] == FCC('A', 'R', '2', '4');
				xr |= f[i] == FCC('X', 'R', '2', '4');
			}
			if (ar && !xr) {
				if (cap > n)
					f[n] = FCC('X', 'R', '2', '4');
				g->count_format_types = n + 1;
			}
		} else {
			g->count_format_types = n + 1;	/* 1a chamada: reserva espaco */
		}
		return 0;
	}
	return real_ioctl(fd, req, arg);
}

/*
 * gbm_bo_{get,set}_user_data do libmali r7p0 (Rockchip) cai com bo de
 * superficie (Kodi guarda ali o framebuffer de cada bo). Tabela propria:
 * os bos de uma superficie sao poucos e vivem enquanto ela vive.
 */
#define NUD 64
static struct { void *bo, *data; void (*destroy)(void *, void *); } ud[NUD];

void gbm_bo_set_user_data(void *bo, void *data, void (*destroy)(void *, void *))
{
	int i, livre = -1;

	for (i = 0; i < NUD; i++) {
		if (ud[i].bo == bo) {
			ud[i].data = data;
			ud[i].destroy = destroy;
			return;
		}
		if (!ud[i].bo && livre < 0)
			livre = i;
	}
	if (livre >= 0) {
		ud[livre].bo = bo;
		ud[livre].data = data;
		ud[livre].destroy = destroy;
	}
}

void *gbm_bo_get_user_data(void *bo)
{
	int i;

	for (i = 0; i < NUD; i++)
		if (ud[i].bo == bo)
			return ud[i].data;
	return 0;
}

/*
 * gbm_surface_has_free_buffers do blob devolve 0 ja com 1 buffer travado;
 * o Kodi entao solta esse mesmo buffer e le a fila vazia. Conta-se aqui os
 * travados: "sem livres" so com 2 (buffer duplo, como no Mesa).
 */
static int travados;

void *gbm_surface_lock_front_buffer(void *s)
{
	static void *(*r)(void *);
	void *bo;

	if (!r)
		r = (void *(*)(void *))dlsym(RTLD_NEXT, "gbm_surface_lock_front_buffer");
	bo = r(s);
	if (bo)
		travados++;
	return bo;
}

void gbm_surface_release_buffer(void *s, void *bo)
{
	static void (*r)(void *, void *);

	if (!r)
		r = (void (*)(void *, void *))dlsym(RTLD_NEXT, "gbm_surface_release_buffer");
	if (bo && travados > 0)
		travados--;
	r(s, bo);
}

int gbm_surface_has_free_buffers(void *s)
{
	(void)s;
	return travados < 2;
}

/*
 * EGL: o libmali r7p0 tem EGL_EXT_image_dma_buf_import, mas nao a extensao
 * _modifiers. O renderizador DRMPRIMEGLES do Kodi 21 pede
 * eglQueryDmaBufFormatsEXT/ModifiersEXT e lanca excecao (SIGABRT) se faltam.
 * Aqui elas existem: anunciam NV12/NV21 (o que o amv4l2w entrega) so com
 * modificador LINEAR, e o eglCreateImageKHR tira os atributos de modificador
 * (o Mali nao os conhece; LINEAR e o unico layout dele).
 */
typedef int32_t vw_EGLint;
typedef unsigned vw_EGLBoolean;
static const vw_EGLint vw_fmts[] = { FCC('N', 'V', '1', '2'), FCC('N', 'V', '2', '1') };
#define NFMTS ((vw_EGLint)(sizeof(vw_fmts) / sizeof(vw_fmts[0])))

static vw_EGLBoolean vw_query_formats(void *dpy, vw_EGLint max, vw_EGLint *f, vw_EGLint *n)
{
	vw_EGLint i;

	(void)dpy;
	if (!n)
		return 0;
	if (max == 0 || !f) {
		*n = NFMTS;
		return 1;
	}
	for (i = 0; i < max && i < NFMTS; i++)
		f[i] = vw_fmts[i];
	*n = i;
	return 1;
}

static vw_EGLBoolean vw_query_modifiers(void *dpy, vw_EGLint fmt, vw_EGLint max,
					uint64_t *mods, vw_EGLBoolean *ext_only, vw_EGLint *n)
{
	vw_EGLint i, ok = 0;

	(void)dpy;
	for (i = 0; i < NFMTS; i++)
		ok |= vw_fmts[i] == fmt;
	if (!n || !ok)
		return 0;
	if (max == 0 || !mods) {
		*n = 1;
		return 1;
	}
	mods[0] = 0; /* DRM_FORMAT_MOD_LINEAR */
	if (ext_only)
		ext_only[0] = 1; /* NV12 so via GL_TEXTURE_EXTERNAL_OES */
	*n = 1;
	return 1;
}

typedef void *(*vw_create_image_t)(void *, void *, unsigned, void *, const vw_EGLint *);
static vw_create_image_t real_create_image;

static void *vw_create_image(void *dpy, void *ctx, unsigned target, void *buf, const vw_EGLint *a)
{
	vw_EGLint l[64];
	int i = 0, j = 0;

	if (!a)
		return real_create_image(dpy, ctx, target, buf, a);
	while (a[i] != 0x3038 /* EGL_NONE */ && j < 62) {
		/* EGL_DMA_BUF_PLANE0..3_MODIFIER_LO/HI_EXT = 0x3443..0x344A */
		if (a[i] < 0x3443 || a[i] > 0x344A) {
			l[j++] = a[i];
			l[j++] = a[i + 1];
		}
		i += 2;
	}
	l[j] = 0x3038;
	return real_create_image(dpy, ctx, target, buf, l);
}

/*
 * EGL_KHR_fence_sync tambem falta; o CEGLFence do Kodi exige. Fence simples:
 * criar = glFinish (GPU terminou), entao ja nasce sinalizada.
 */
static int vw_sync_obj;

static void *vw_create_sync(void *dpy, unsigned tipo, const vw_EGLint *a)
{
	static void (*fin)(void);

	(void)dpy; (void)tipo; (void)a;
	if (!fin)
		fin = (void (*)(void))dlsym(RTLD_DEFAULT, "glFinish");
	if (fin)
		fin();
	return &vw_sync_obj;
}

static vw_EGLBoolean vw_destroy_sync(void *dpy, void *s)
{
	(void)dpy; (void)s;
	return 1;
}

static vw_EGLint vw_client_wait_sync(void *dpy, void *s, vw_EGLint fl, uint64_t t)
{
	(void)dpy; (void)s; (void)fl; (void)t;
	return 0x30F6; /* EGL_CONDITION_SATISFIED_KHR */
}

static vw_EGLBoolean vw_get_sync_attrib(void *dpy, void *s, vw_EGLint attr, vw_EGLint *v)
{
	(void)dpy; (void)s;
	if (!v)
		return 0;
	if (attr == 0x30F1)      /* EGL_SYNC_STATUS_KHR */
		*v = 0x30F2;     /* EGL_SIGNALED_KHR */
	else if (attr == 0x30F7) /* EGL_SYNC_TYPE_KHR */
		*v = 0x30F9;     /* EGL_SYNC_FENCE_KHR */
	else if (attr == 0x30F8) /* EGL_SYNC_CONDITION_KHR */
		*v = 0x30F0;     /* EGL_SYNC_PRIOR_COMMANDS_COMPLETE_KHR */
	else
		return 0;
	return 1;
}

static vw_EGLint vw_wait_sync(void *dpy, void *s, vw_EGLint fl)
{
	(void)dpy; (void)s; (void)fl;
	return 1; /* EGL_TRUE: a fence ja nasce sinalizada */
}

static vw_EGLint vw_dup_native_fence(void *dpy, void *s)
{
	(void)dpy; (void)s;
	return -1; /* EGL_NO_NATIVE_FENCE_FD_ANDROID */
}

void *eglGetProcAddress(const char *nome)
{
	static void *(*real)(const char *);

	if (!real)
		real = (void *(*)(const char *))dlsym(RTLD_NEXT, "eglGetProcAddress");
	if (!strcmp(nome, "eglCreateSyncKHR"))
		return (void *)vw_create_sync;
	if (!strcmp(nome, "eglDestroySyncKHR"))
		return (void *)vw_destroy_sync;
	if (!strcmp(nome, "eglClientWaitSyncKHR"))
		return (void *)vw_client_wait_sync;
	if (!strcmp(nome, "eglGetSyncAttribKHR"))
		return (void *)vw_get_sync_attrib;
	if (!strcmp(nome, "eglWaitSyncKHR"))
		return (void *)vw_wait_sync;
	if (!strcmp(nome, "eglDupNativeFenceFDANDROID"))
		return (void *)vw_dup_native_fence;
	if (!strcmp(nome, "eglQueryDmaBufFormatsEXT"))
		return (void *)vw_query_formats;
	if (!strcmp(nome, "eglQueryDmaBufModifiersEXT"))
		return (void *)vw_query_modifiers;
	if (!strcmp(nome, "eglCreateImageKHR")) {
		if (!real_create_image)
			real_create_image = (vw_create_image_t)real(nome);
		return real_create_image ? (void *)vw_create_image : NULL;
	}
	{
		void *p = real ? real(nome) : NULL;
#ifdef VW_DEBUG
		FILE *f = fopen("/tmp/mesonfb.log", "a");

		if (f) {
			fprintf(f, "%s %p\n", nome, p);
			fclose(f);
		}
#endif
		return p;
	}
}
