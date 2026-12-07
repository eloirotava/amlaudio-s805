/*
 * vplay-es: entrega um ES H.264 (anexo B, stdin ou arquivo) ao amstream do
 * amvdecw (decodificador vendor -> VD1, zero copia). Sai quando o buffer de
 * video esvazia. Uso: vplay-es ARQ|- [larg alt fps]
 */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define M 'S'
#define IOC_VFORMAT	_IOW(M, 0x04, int)
#define IOC_VB_STATUS	_IOR(M, 0x08, unsigned long)
#define IOC_SYSINFO	_IOW(M, 0x0a, int)
#define IOC_PORT_INIT	_IO(M, 0x11)
#define IOC_SYNCENABLE	_IOW(M, 0x43, unsigned long)
#define VFORMAT_H264	2

struct dec_sysinfo {
	unsigned int format, width, height, rate, extra, status, ratio;
	void *param;
};
struct buf_status { int size, data_len, free_len; unsigned int rp, wp; };
struct am_io_param {
	int data;
	int len;
	union { char buf[1]; struct buf_status status; char pad[64]; };
};

int main(int argc, char **argv)
{
	struct dec_sysinfo si = { 0 };
	static char buf[64 * 1024];
	struct am_io_param p;
	double fps;
	int fd, in, n, i;

	if (argc < 2) {
		fprintf(stderr, "uso: %s ARQ|- [larg alt fps]\n", argv[0]);
		return 2;
	}
	in = strcmp(argv[1], "-") ? open(argv[1], O_RDONLY) : 0;
	fd = open("/dev/amstream_vbuf", O_RDWR);
	if (in < 0 || fd < 0) {
		perror("open");
		return 1;
	}
	fps = argc > 4 ? atof(argv[4]) : 30;
	if (fps < 1)
		fps = 30;
	si.format = 2;
	si.width = argc > 3 ? atoi(argv[2]) : 1920;
	si.height = argc > 3 ? atoi(argv[3]) : 1080;
	si.rate = (unsigned int)(96000 / fps + 0.5);	/* duracao do quadro em 1/96000 s */
	si.param = (void *)0x02UL;			/* sync_outside: ES sem PTS */
	if (ioctl(fd, IOC_VFORMAT, VFORMAT_H264) || ioctl(fd, IOC_SYSINFO, &si)) {
		perror("ioctl formato");
		return 1;
	}
	ioctl(fd, IOC_SYNCENABLE, 0UL);
	if (ioctl(fd, IOC_PORT_INIT, 0)) {
		perror("port_init");
		return 1;
	}
	while ((n = read(in, buf, sizeof(buf))) > 0) {
		char *q = buf;

		while (n > 0) {
			int w = write(fd, q, n);

			if (w < 0) {
				if (errno == EAGAIN || errno == EINTR) {
					usleep(2000);
					continue;
				}
				perror("write");
				return 1;
			}
			q += w;
			n -= w;
		}
	}
	/* fim do arquivo: espera o decodificador consumir o buffer */
	for (i = 0; i < 600; i++) {
		memset(&p, 0, sizeof(p));
		if (ioctl(fd, IOC_VB_STATUS, &p) || p.status.data_len < 1024)
			break;
		usleep(50000);
	}
	usleep(500000);
	close(fd);
	return 0;
}
