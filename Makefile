CC = ../rpi-buildroot-2026.08/output/host/bin/aarch64-linux-gcc
CFLAGS = -Wall -Werror

all: sensor_test camera_test

sensor_test: sensor_test.o sensor.o
	$(CC) $(CFLAGS) -o sensor_test sensor_test.o sensor.o -lgpiod

sensor_test.o: sensor.h sensor_test.c
	$(CC) $(CFLAGS) -c sensor_test.c

sensor.o: sensor.h sensor.c
	$(CC) $(CFLAGS) -c sensor.c

camera_test: camera_test.o camera.o
	$(CC) $(CFLAGS) -o camera_test camera_test.o camera.o

camera_test.o: camera.h camera_test.c
	$(CC) $(CFLAGS) -c camera_test.c

camera.o: camera.h camera.c
	$(CC) $(CFLAGS) -c camera.c

clean: 
	rm sensor_test camera_test *.o