CC = ../rpi-buildroot-2026.08/output/host/bin/aarch64-linux-gcc
CFLAGS = -Wall -Werror

all: sensor_test camera_test

sensor_test: sensor_test.o sensor.o
	$(CC) $(CFLAGS) -o sensor_test sensor_test.o sensor.o -lgpiod

sensor_test.o: sensor.h sensor_test.c
	$(CC) $(CFLAGS) -c sensor_test.c

sensor.o: sensor.h sensor.c
	$(CC) $(CFLAGS) -c sensor.c

camera_test: camera_test.c
	$(CC) $(CFLAGS) -o camera_test camera_test.c


clean: 
	rm sensor_test camera_test *.o