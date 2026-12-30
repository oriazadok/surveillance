#ifndef SENSOR_H
#define SENSOR_H

#include <gpiod.h>

#define CHIP "/dev/gpiochip0"
#define TRIG_GPIO 23
#define ECHO_GPIO 24

// Max wait for the Echo pulse to start and to end. A 4 m echo (SENSOR_MAX_CM)
// takes ~23 ms (58 us per cm), so 25 ms covers it with a small margin.
// Without it, a missed pulse would make the loop wait forever.
#define SENSOR_TIMEOUT_US 25000
#define SENSOR_MAX_CM 400.0

#define SENSOR_OUT_OF_RANGE     (-1.0)  // Sensor answered, but nothing within range

// Error values
#define SENSOR_ERR_NO_PULSE     (-2.0)  // No Echo pulse after the trigger: sensor not answering, wire disconnected, or pulse missed
#define SENSOR_ERR_GPIO         (-3.0)  // A libgpiod call failed

typedef struct {
    struct gpiod_chip *chip;
    struct gpiod_line *trig;
    struct gpiod_line *echo;
} sensor_t;

/**
 * This function init the sensor
 * Returns 0 on success, -1 on failure
 */
int sensor_init(sensor_t *s);

/**
 * This function make one time measurement distance and return the value in cm
 * Returns:
 *   >= 0                    the distance in centimeters
 *   SENSOR_OUT_OF_RANGE     nothing within range (Echo pulse too long); normal, not an error
 *   SENSOR_ERR_NO_PULSE     no Echo pulse after the trigger
 *   SENSOR_ERR_GPIO         a libgpiod call failed; errno is set
 */
double sensor_measure(sensor_t *s);

/**
 * This function release the lines and close the chip
 */
void sensor_destroy(sensor_t *s);

#endif
