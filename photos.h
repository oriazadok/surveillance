#ifndef PHOTOS_H
#define PHOTOS_H

#include <stddef.h>

#define PHOTOS_BASE_DIR "/var/lib/surveillance"
#define PHOTO_DIR       PHOTOS_BASE_DIR "/photos"

/**
 * This function creates the photo folders (fine if they already exist).
 * Returns 0 on success, -1 on failure (errno is set).
 */
int photos_init(void);

/**
 * This function writes a new photo path, named by the current time:
 * PHOTO_DIR/YYYYMMDD_HHMMSS.jpg
 */
void photos_make_path(char *path, size_t size);

/**
 * This function deletes the oldest photos until at most max_photos are left.
 */
void photos_delete_oldest(int max_photos);

#endif

