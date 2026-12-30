#include <unistd.h>
#include <time.h>
#include <errno.h>
#include "sensor.h"

// Time from a to b, in microseconds
static long elapsed_us(const struct timespec *a, const struct timespec *b) {
    return (b->tv_sec - a->tv_sec) * 1000000L
        + (b->tv_nsec - a->tv_nsec) / 1000L;
}

// Clean up after a failed init, keeping the errno of the failure
static void init_failed(sensor_t *s) {
    int saved_errno = errno;
    sensor_destroy(s);
    errno = saved_errno;
}

int sensor_init(sensor_t *s) {

    s->chip = NULL;
    s->trig = NULL;
    s->echo = NULL;

    s->chip = gpiod_chip_open(CHIP);
    if(s->chip == NULL) {
        return -1;
    }

    s->trig = gpiod_chip_get_line(s->chip, TRIG_GPIO);
    s->echo = gpiod_chip_get_line(s->chip, ECHO_GPIO);
    if(s->trig == NULL || s->echo == NULL) {
        // Lines not requested yet: only the chip needs closing
        s->trig = NULL;
        s->echo = NULL;
        init_failed(s);
        return -1;
    }

    if(gpiod_line_request_output(s->trig, "Trig", 0) < 0) {
        // Neither line is requested: only the chip needs closing
        s->trig = NULL;
        s->echo = NULL;
        init_failed(s);
        return -1;
    }

    if(gpiod_line_request_input(s->echo, "Echo") < 0) {
        // Trig is requested, Echo is not: release Trig and close the chip
        s->echo = NULL;
        init_failed(s);
        return -1;
    }

    return 0;
}

double sensor_measure(sensor_t *s) {

    struct timespec wait_start, start, end;
    int value;

    // Trigger pulse: 10 us high
    if(gpiod_line_set_value(s->trig, 1) < 0) {
        return SENSOR_ERR_GPIO;
    }
    usleep(10);
    if(gpiod_line_set_value(s->trig, 0) < 0) {
        return SENSOR_ERR_GPIO;
    }

    // The sensor now sends 8 beeps by itself.
    // Wait for Echo to go high: the beeps are sent, and the time starts here.
    clock_gettime(CLOCK_MONOTONIC, &wait_start);
    do {
        value = gpiod_line_get_value(s->echo);
        if(value < 0) {
            return SENSOR_ERR_GPIO;
        }
        clock_gettime(CLOCK_MONOTONIC, &start);

        if(elapsed_us(&wait_start, &start) > SENSOR_TIMEOUT_US) {
            return SENSOR_ERR_NO_PULSE;
        }

    } while(value == 0);

    // Wait for Echo to go low: the echo came back, and the time ends here
    do {
        value = gpiod_line_get_value(s->echo);
        if(value < 0) {
            return SENSOR_ERR_GPIO;
        }
        clock_gettime(CLOCK_MONOTONIC, &end);

        if(elapsed_us(&start, &end) > SENSOR_TIMEOUT_US) {
            return SENSOR_OUT_OF_RANGE;
        }

    } while(value == 1);

    // Calculate the distance: sound takes ~58 us per cm (there and back)
    long time_passed = elapsed_us(&start, &end);
    double distance_cm = time_passed / 58.0;

    // Above the sensor's range: reflections, not a real distance
    if(distance_cm > SENSOR_MAX_CM) {
        return SENSOR_OUT_OF_RANGE;
    }

    return distance_cm;
}

void sensor_destroy(sensor_t *s) {

    if(s == NULL) {
        return;
    }

    if(s->trig != NULL) {
        gpiod_line_release(s->trig);
        s->trig = NULL;
    }

    if(s->echo != NULL) {
        gpiod_line_release(s->echo);
        s->echo = NULL;
    }

    if(s->chip != NULL) {
        gpiod_chip_close(s->chip);
        s->chip = NULL;
    }
}

