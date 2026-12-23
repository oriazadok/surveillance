#include <stdio.h>
#include <unistd.h>
#include <gpiod.h>

#define PATH "/dev/gpiochip0"
#define TRIG_GPIO 23
#define ECHO_GPIO 24


static long elapsed_us(const struct timespec *a, const struct timespec *b)
{
    return (b->tv_sec - a->tv_sec) * 1000000L      /* seconds difference → µs */
         + (b->tv_nsec - a->tv_nsec) / 1000L;      /* nanoseconds difference → µs */
}

int main() {

    struct timespec wait_start, start, end, now;
    int value;

    struct gpiod_chip *chip;

    struct gpiod_line *trig;
    struct gpiod_line *echo;

    chip = gpiod_chip_open(PATH);

    trig = gpiod_chip_get_line(chip, TRIG_GPIO);
    echo = gpiod_chip_get_line(chip, ECHO_GPIO);

    if(gpiod_line_request_output(trig, "Trig", 0) < 0) {
        perror("input");
    } 
    if(gpiod_line_request_input(echo, "Echo") < 0) {
        perror("output");
    } 

    while(1) {
        gpiod_line_set_value(trig, 1);
        usleep(100000);
        gpiod_line_set_value(trig, 0);
        
        clock_gettime(CLOCK_MONOTONIC, &wait_start);

        do {
            value = gpiod_line_get_value(echo);
            if(value < 0) {
                perror("gpiod_line_get_value");
            }
            clock_gettime(CLOCK_MONOTONIC, &now);

        } while(value == 0);

        start = now;

        do {
            value = gpiod_line_get_value(echo);
            if(value < 0) {
                perror("gpiod_line_get_value");
            }
            clock_gettime(CLOCK_MONOTONIC, &now);

        } while(value == 1);

        end = now;

        long pulse_us = elapsed_us(&start, &end);
        double dis_cm = pulse_us / 58.0;

        printf("dis: %.1f cm\n", dis_cm);


    }



    gpiod_line_release(trig);
    gpiod_line_release(echo);

    gpiod_chip_close(chip);

    return 0;
}