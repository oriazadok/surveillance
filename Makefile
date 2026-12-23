CC = ../rpi-buildroot-2026.08/output/host/bin/aarch64-linux-gcc
CFLAGS = -Wall -Werror

all: sensor_test cam_test

sensor_test: sensor_test.o sensor.o
	$(CC) $(CFLAGS) -o sensor_test sensor_test.o sensor.o -lgpiod

sensor_test.o: sensor.h sensor_test.c
	$(CC) $(CFLAGS) -c sensor_test.c

sensor.o: sensor.h sensor.c
	$(CC) $(CFLAGS) -c sensor.c

cam_test: cam_test.c
	$(CC) $(CFLAGS) -o cam_test cam_test.c


clean: 
	rm sensor_test cam_test *.o