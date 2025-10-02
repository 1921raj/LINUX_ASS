# Minimal Makefile for kernel module

obj-m += vicharak_driver.o   # replace with your .c file name

all:
	make -C /lib/modules/$(shell uname -r)/build M=$(PWD) modules

clean:
	make -C /lib/modules/$(shell uname -r)/build M=$(PWD) clean
