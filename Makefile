CC = ../rpi-buildroot-2026.08/output/host/bin/aarch64-linux-gcc
CFLAGS = -Wall -Werror

all: surveillance sensor_test camera_test

surveillance: surveillance.o config.o sensor.o camera.o sender.o
	$(CC) $(CFLAGS) -o surveillance surveillance.o config.o  sensor.o  camera.o sender.o -lgpiod -pthread

surveillance.o: config.h sensor.h camera.h sender.h surveillance.c
	$(CC) $(CFLAGS) -c surveillance.c

sensor_test: sensor_test.o sensor.o
	$(CC) $(CFLAGS) -o sensor_test sensor_test.o sensor.o -lgpiod

camera_test: camera_test.o camera.o
	$(CC) $(CFLAGS) -o camera_test camera_test.o camera.o

sensor_test.o: sensor.h sensor_test.c
	$(CC) $(CFLAGS) -c sensor_test.c

camera_test.o: camera.h camera_test.c
	$(CC) $(CFLAGS) -c camera_test.c

config.o: config.h config.c
	$(CC) $(CFLAGS) -c config.c

sensor.o: sensor.h sensor.c
	$(CC) $(CFLAGS) -c sensor.c

camera.o: camera.h camera.c
	$(CC) $(CFLAGS) -c camera.c

sender.o: sender.h sender.c
	$(CC) $(CFLAGS) -c sender.c

clean: 
	rm -f surveillance sensor_test camera_test *.o

