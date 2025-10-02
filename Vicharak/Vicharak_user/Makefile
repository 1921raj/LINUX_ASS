all: configurator filler_blocking reader

configurator: configurator.c
	gcc -Wall configurator.c -o configurator

filler_blocking: filler_blocking.c
	gcc -Wall filler_blocking.c -o filler_blocking

reader: reader.c
	gcc -Wall reader.c -o reader

clean:
	rm -f configurator filler_blocking reader

