CC = ../rpi-buildroot-2026.08/output/host/bin/aarch64-linux-gcc
CFLAGS = -Wall -Werror

all: surveillance

surveillance: surveillance.o config.o photos.o sensor.o camera.o sender.o
	$(CC) $(CFLAGS) -o surveillance surveillance.o config.o photos.o sensor.o camera.o sender.o -lgpiod -pthread

surveillance.o: config.h photos.h sensor.h camera.h sender.h surveillance.c
	$(CC) $(CFLAGS) -c surveillance.c

config.o: config.h config.c
	$(CC) $(CFLAGS) -c config.c

photos.o: photos.h photos.c
	$(CC) $(CFLAGS) -c photos.c

sensor.o: sensor.h sensor.c
	$(CC) $(CFLAGS) -c sensor.c

camera.o: camera.h camera.c
	$(CC) $(CFLAGS) -c camera.c

sender.o: sender.h sender.c
	$(CC) $(CFLAGS) -c sender.c

clean: 
	rm -f surveillance *.o

