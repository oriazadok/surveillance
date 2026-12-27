#ifndef CONFIG_H
#define CONFIG_H

#define CONFIG_DEFAULT_FILE "/etc/surveillance/surveillance.conf"

typedef struct {
    char   phone_ip[64];
    int    phone_port;
    double alert_distance_cm;
    int    cooldown_sec;
    int    ack_timeout_sec;
    int    max_photos;
} config_t;

/**
 * Fills cfg with the built-in default settings.
 */
void config_defaults(config_t *cfg);

/**
 * Reads "key = value" lines from path into cfg (call config_defaults first).
 * Missing keys keep their current value; unknown keys and bad lines are skipped.
 * Returns 0 on success, -1 if the file cannot be opened (errno is set).
 */
int config_load(config_t *cfg, const char *path);

#endif
