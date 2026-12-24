#ifndef SENSOR_H
#define SENSOR_H

#include <gpiod.h>

#define CHIP "/dev/gpiochip0"
#define TRIG_GPIO 23
#define ECHO_GPIO 24

#define SENSOR_OUT_OF_RANGE     (-1.0)  // sensor answered, but nothing within range

// Error values
#define SENSOR_ERR_NO_RESPONSE  (-2.0)  // Echo never went high: sensor did not answer the trigger
#define SENSOR_ERR_GPIO         (-3.0)  // a libgpiod call failed 

typedef struct {
    struct gpiod_chip *chip;
    struct gpiod_line *trig;
    struct gpiod_line *echo;
} sensor_t;

/**
 * This function init the sensor
 * trig_line and echo_line has defaults, pass 0 for keep defaults
 * Returns 0 on success, -1 on failure
 */
int sensor_init(sensor_t *s, unsigned int trig_line, unsigned int echo_line);

/**
 * This function make one time measurement distance and return the value in cm
 * Returns:
 *   >= 0                    the distance in centimeters
 *   SENSOR_OUT_OF_RANGE     nothing within range (Echo pulse too long); normal, not an error
 *   SENSOR_ERR_NO_RESPONSE  the sensor did not answer the trigger
 *   SENSOR_ERR_GPIO         a libgpiod call failed; errno is set
 */
double sensor_measure(sensor_t *s);

/**
 * This function Release the lines and close the chip
 */
void sensor_destroy(sensor_t *s);


#endif