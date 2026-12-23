CC = ../rpi-buildroot-2026.08/output/host/bin/aarch64-linux-gcc
CFLAGS = -Wall -Werror

all: sensor_test cam_test

sensor_test: sensor_test.c
	$(CC) $(CFLAGS) -o sensor_test sensor_test.c -lgpiod

cam_test: cam_test.c
	$(CC) $(CFLAGS) -o cam_test cam_test.c


clean: 
	rm sensor_test cam_test