#include <stdio.h>
#include <unistd.h>
#include "sensor.h"

static long elapsed_us(const struct timespec *a, const struct timespec *b)
{
    return (b->tv_sec - a->tv_sec) * 1000000L      /* seconds difference → µs */
         + (b->tv_nsec - a->tv_nsec) / 1000L;      /* nanoseconds difference → µs */
}

int sensor_init(sensor_t *s, unsigned int trig_line, unsigned int echo_line) {

    s->chip = gpiod_chip_open(CHIP);
    s->trig = gpiod_chip_get_line(s->chip, TRIG_GPIO);
    s->echo = gpiod_chip_get_line(s->chip, ECHO_GPIO);

    if(gpiod_line_request_output(s->trig, "Trig", 0) < 0) {
        perror("input");
    } 

    if(gpiod_line_request_input(s->echo, "Echo") < 0) {
        perror("output");
    } 

    return 0;

}

double sensor_measure(sensor_t *s) {

    struct timespec wait_start, start, end, now;
    int value;

    gpiod_line_set_value(s->trig, 1);
    usleep(10);
    gpiod_line_set_value(s->trig, 0);
    
    clock_gettime(CLOCK_MONOTONIC, &wait_start);
    do {
        value = gpiod_line_get_value(s->echo);
        if(value < 0) {
            perror("gpiod_line_get_value");
        }
        clock_gettime(CLOCK_MONOTONIC, &now);

    } while(value == 0);

    start = now;

    do {
        value = gpiod_line_get_value(s->echo);
        if(value < 0) {
            perror("gpiod_line_get_value");
        }
        clock_gettime(CLOCK_MONOTONIC, &now);

    } while(value == 1);

    end = now;

    long pulse_us = elapsed_us(&start, &end);
    double dis_cm = pulse_us / 58.0;

    return dis_cm;
    
}

void sensor_destroy(sensor_t *s) {
    gpiod_line_release(s->trig);
    gpiod_line_release(s->echo);

    gpiod_chip_close(s->chip);
}



