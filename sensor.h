#ifndef SENSOR_H
#define SENSOR_H

#include <gpiod.h>

#define CHIP "/dev/gpiochip0"
#define TRIG_GPIO 23
#define ECHO_GPIO 24

typedef struct {
    struct gpiod_chip *chip;
    struct gpiod_line *trig;
    struct gpiod_line *echo;
} sensor_t;

/**
 * This function init the sensor
 */
int sensor_init(sensor_t *s, unsigned int trig_line, unsigned int echo_line);

/**
 * This function measure distance and return yhe value in cm
 */
double sensor_measure(sensor_t *s);

/**
 * This function Release the lines and close the chip
 */
void sensor_destroy(sensor_t *s);


#endif