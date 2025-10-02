// filler_blocking.c
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

#define DRIVER_NAME "/dev/vicharak"
#define PUSH_DATA _IOW('a', 'b', struct data * )
#define GET_STATUS _IOR('a', 'd', struct status * )

struct data { int length; char *data; };
struct status { int buf_size; int used; int free_space; };

int main(int argc, char **argv) {
    const char *msg = "hello-blocking";
    if (argc > 1) msg = argv[1];

    int fd = open(DRIVER_NAME, O_RDWR);
    if (fd < 0) { perror("open"); return 1; }

    struct data d;
    d.length = strlen(msg);
    d.data = (char *)msg;

    printf("PUSHing %d bytes (this may block if buffer full)...\n", d.length);
    if (ioctl(fd, PUSH_DATA, &d) < 0) {
        perror("ioctl PUSH_DATA");
        close(fd);
        return 1;
    }
    printf("pushed successfully\n");

    /* query status */
    struct status s;
    if (ioctl(fd, GET_STATUS, &s) == 0) {
        printf("status: buf_size=%d used=%d free=%d\n", s.buf_size, s.used, s.free_space);
    }

    close(fd);
    return 0;
}
