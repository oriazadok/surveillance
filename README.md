# surveillance

A surveillance program for the Raspberry Pi 5.
An HC-SR04 ultrasonic sensor watches for something closer than 1 m.
When it sees one, a USB camera takes a JPEG photo, and the photo is sent
over Wi-Fi to an Android app, which shows a notification.

## How it works

```
HC-SR04 ──► sensor thread ──(3 close readings in a row)──► camera thread
                                                              │
                                               take photo (V4L2, MJPEG)
                                                              │
                                     save /var/lib/surveillance/photos/YYYYMMDD_HHMMSS.jpg
                                                              │
                                     send over TCP to the phone, wait for 'K'
                                                              │
                                     log "OK <photo>" or "FAILED <photo>" (syslog)
```

The program has three threads:

- **Sensor thread:** reads the distance every 100 ms. Three readings in a row
  below `alert_distance_cm` trigger an alert. After an alert it waits
  `cooldown_sec` seconds before it can trigger again.
- **Camera thread:** waits for an alert (mutex + condition variable), takes
  a photo, deletes the oldest photos so only the newest `max_photos` are kept,
  and sends the photo to the phone. If sending fails, it waits 5 s and tries
  once more.
- **Main thread (watchdog):** every second it checks that each thread is still
  alive (heartbeats). A thread that is stuck for more than 20 s is cancelled,
  its device is opened again, and the thread is started again. If that fails,
  the program exits with code 1.

`SIGINT` or `SIGTERM` stops the program cleanly: the threads are cancelled
and joined, and the camera and GPIO are closed.

## Files

| File | What it does |
|---|---|
| `surveillance.c` | `main`, the two threads and the watchdog |
| `photos.c` / `photos.h` | the photo folder: create it, name new photos, keep only the newest `max_photos` |
| `sensor.c` / `sensor.h` | HC-SR04 driver (libgpiod): distance in cm, with timeouts |
| `camera.c` / `camera.h` | USB camera driver (V4L2, mmap buffers): take one JPEG photo |
| `sender.c` / `sender.h` | send one photo to the phone over TCP |
| `config.c` / `config.h` | read the config file (`key = value`), with built-in defaults |
| `surveillance.conf` | the default config file |
| `Makefile` | builds `surveillance` |

## Hardware

| Part | Connection |
|---|---|
| HC-SR04 `TRIG` | GPIO 23 (`/dev/gpiochip0`) |
| HC-SR04 `ECHO` | GPIO 24 (`/dev/gpiochip0`) |
| USB camera | a UVC camera, used at 1280x720 MJPEG (tested with Genius FaceCam 1000X) |

## Configuration

```bash
surveillance                 # reads /etc/surveillance/surveillance.conf
surveillance -c <path>       # reads another config file
```

Any key that is missing keeps its built-in default.

```
phone_ip = 172.20.10.9
phone_port = 8456
alert_distance_cm = 100
cooldown_sec = 10
ack_timeout_sec = 5
max_photos = 100
```

| Key | Meaning |
|---|---|
| `phone_ip` | IP address of the phone running the app |
| `phone_port` | TCP port the app listens on |
| `alert_distance_cm` | an object closer than this triggers an alert |
| `cooldown_sec` | time to wait after an alert before the next one |
| `ack_timeout_sec` | send and receive timeout on the connection, in seconds |
| `max_photos` | how many photos to keep (the oldest are deleted) |

## Output

- **Photos:** `/var/lib/surveillance/photos/YYYYMMDD_HHMMSS.jpg`
  (the folder is created if it doesn't exist)
- **Events:** written with `syslog()`, facility `LOG_LOCAL0`, one line per event:

```
OK /var/lib/surveillance/photos/20261229_221204.jpg
FAILED /var/lib/surveillance/photos/20261229_221214.jpg
watchdog: sensor thread stuck, restarting
```

## Protocol with the phone

The phone is the TCP server; the program connects once per photo.

1. program → phone: the photo size, 4 bytes, big-endian (`htonl`)
2. program → phone: the JPEG bytes
3. phone → program: one byte, `'K'`, when the photo was saved

Without the `'K'` within `ack_timeout_sec`, the send counts as failed.

## Building

```bash
make
make clean
```

The `Makefile` uses an aarch64 cross-compiler (`CC`). To use a different one:

```bash
make CC=<path to aarch64-linux-gcc>
```

Requires libgpiod v1 and pthreads.

