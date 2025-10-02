// reader.c
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <stdlib.h>
#include <string.h>

#define DRIVER_NAME "/dev/vicharak"
#define POP_DATA _IOR('a', 'c', struct data * )

struct data { int length; char *data; };

int main(int argc, char **argv) {
    int bufsize = 1024;
    if (argc > 1) bufsize = atoi(argv[1]);
    char *buf = malloc(bufsize);
    if (!buf) { perror("malloc"); return 1; }

    int fd = open(DRIVER_NAME, O_RDWR);
    if (fd < 0) { perror("open"); free(buf); return 1; }

    struct data d;
    d.length = bufsize;
    d.data = buf;

    printf("calling POP_DATA (blocking until message available)...\n");
    if (ioctl(fd, POP_DATA, &d) < 0) {
        perror("ioctl POP_DATA");
        close(fd);
        free(buf);
        return 1;
    }

    printf("popped (%d bytes): ", d.length);
    fwrite(buf, 1, d.length, stdout);
    printf("\n");

    close(fd);
    free(buf);
    return 0;
}
