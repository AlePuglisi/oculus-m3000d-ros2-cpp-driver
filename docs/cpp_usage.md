# C++ Application: Usage

Before starting, connect the sonar as described in [Sensor Set Up](quickstart_sensor.md), and close Oculus ViewPoint and
the ROS2 driver: the sonar serves one program at a time.

:::{warning}
The sonar must be underwater whenever it is powered. By default the application starts the pings as soon as it finds the
sonar: use `--standby` to decide yourself when to start.
:::

```bash
./build/oculus_app/oculus_gui            # or oculus_cv_viewer
```

The sonar is found from its network broadcast: there is no address to configure.

## Qt interface

```{figure} assets/images/cpp_gui.png
:width: 100%
:alt: oculus_gui with the sonar image on the left and the control panels on the right

`oculus_gui` connected to the simulator (invented scene).
```

| Panel | Content |
|---|---|
| Top | Connection, temperature, measured ping rate and bandwidth, and the button to start and stop the pings |
| **Sonar** | [Settings of the sonar](#sonar-settings) |
| **Display** | Grid, information box, fan or polar view, colours, brightness, orientation. No effect on the sonar or on the raw data |
| **Processing** | [Processing steps](cpp_processing.md) of the image, each with its own sliders |
| **Recording** | [Save image, Record video, Record raw](#save-and-record), and the output folder |

The status bar shows the range and bearing under the mouse, and the number of images received and displayed per second.

| Key | Action | Key | Action |
|---|---|---|---|
| `Space` | start / stop the pings | `P` | show / hide the control panel |
| `S` | save the image | `F11` | full screen |
| `V` | start / stop the video | `Ctrl+S` | save the settings as default |
| `R` | start / stop the raw recording | `Ctrl+Q` | quit |
| `G` | grid | `I` | information box |

## OpenCV window

```{figure} assets/images/cpp_cv_viewer.png
:width: 100%
:alt: oculus_cv_viewer, with the OpenCV window on the left and the control window on the right

`oculus_cv_viewer` with its control window, connected to the simulator.
```

The control window has the same panels as `oculus_gui`. With `--no-controls` only the image opens. The keys work when the
image window is selected:

| Key | Action | Key | Action |
|---|---|---|---|
| `Space` | start / stop the pings | `s` | save the image |
| `+` `-` | range | `v` | start / stop the video |
| `]` `[` | gain | `r` | start / stop the raw recording |
| `m` | frequency, 1.2 or 3.0 MHz | `g` | grid |
| `c` | colours | `i` | information box |
| `p` | fan or polar view | `q` `Esc` | quit |

## Information and grid

The information box contains measured values, not the configured ones:

- **Ping rate**: pings received per second.
- **Bandwidth**: data received from the sonar.
- **Max range**: distance covered by the image.
- Frequency, beams, bits per sample, temperature and time of the ping.

The grid draws arcs with their distance in metres on both sides of the fan, and lines with their bearing in degrees.

## Sonar settings

The settings have the names, values and limits of the ROS2 parameters: see the
[Configuration Reference](configuration.md#acquisition). The differences are:

- Several settings can change at once. They are sent to the sonar while it pings, without a restart.
- The panel always shows what the sonar uses. A setting refused by the sonar goes back to its previous value, with a message.
- The settings are sent again after a lost connection.

:::{tip}
The default **Network speed** of 10 Mbit/s often limits the ping rate more than **Max. ping rate**. Raise it if your link
allows it, or reduce the size of the pings with 8-bit samples or 256 beams. See
[Ping rate and bandwidth](configuration.md#ping-rate-and-bandwidth).
:::

### Standby and temperature

The sonar goes to standby when you stop the pings, when the application closes (also with `Ctrl+C`), and when its
temperature exceeds `temperature_stop`. After an overheating it starts again only when you ask for it.

:::{warning}
If the application is killed, or the cable is disconnected while pinging, the sonar does not receive the standby command and
continues to ping. Switch its power off before taking it out of the water.
:::

## Save and record

The files go in `~/oculus_recordings`, or in the folder chosen in the interface or with `--output`.

| Action | Files | Content |
|---|---|---|
| Save image | `sonar_<date>.png` | The picture as displayed, with grid and information if they are on |
| | `sonar_<date>_raw.png` | Raw echoes (8 or 16 bits, as sent by the sonar), without any processing: one row per range, one column per beam |
| | `sonar_<date>_raw.yaml` | Range, bearings, row gains, attitude, temperature... to interpret the raw image |
| Record video | `sonar_<date>.mp4` | The stream as displayed, at its real speed |
| Record raw | `sonar_<date>.oculus` | All the pings exactly as sent by the sonar: the best choice for processing the data later |

A slow disk does not slow down the sonar: the pictures and the raw data wait in memory, and the interface tells you if some had to be
discarded.

The raw image can be opened with any tool. In Python:

```python
import cv2, numpy as np

raw = cv2.imread("sonar_20260101_120000_000_raw.png", cv2.IMREAD_UNCHANGED)
info = cv2.FileStorage("sonar_20260101_120000_000_raw.yaml", cv2.FILE_STORAGE_READ)

def values(name):
    node = info.getNode(name)
    return np.array([node.at(i).real() for i in range(node.size())])

ranges = (np.arange(raw.shape[0]) + 0.5) * info.getNode("range_resolution_m").real()   # distance of each row [m]
bearings = values("bearings_deg")                                 # angle of each column [deg]
amplitude = raw / np.sqrt(values("row_gains"))[:, np.newaxis]     # without the gain of the sonar
```

### Replay

```bash
./build/oculus_app/oculus_gui --replay ~/oculus_recordings/sonar_20260101_120000_000.oculus
```

The recording is played at its original speed and starts again at the end (`--once` plays it a single time). Display,
processing, pictures and videos work as with a live sonar, so you can develop an algorithm or make a video later. The start / stop
button pauses it, and the sonar settings have no effect.

(options)=
## Options

| Option | Effect |
|---|---|
| `-c`, `--config FILE` | Use this configuration file |
| `-r`, `--replay FILE` | Replay a `.oculus` recording |
| `--once` | Stop at the end of the recording |
| `-s`, `--standby` | Do not ping until you start it |
| `-o`, `--output FOLDER` | Folder of the pictures, videos and raw data |
| `--size WxH` | Size of the picture, for example `1200x900` |
| `--no-controls` | `oculus_cv_viewer` only: no control window |
| `--save-config FILE` | Write a configuration file with the current values, and exit |

## Configuration file

`Ctrl+S` in `oculus_gui` saves all the current settings in `~/.config/oculus_app/oculus_app.yaml`, which both programs read at
startup. For several set-ups, keep several files:

```bash
./build/oculus_app/oculus_gui --save-config harbour.yaml      # then edit it
./build/oculus_app/oculus_gui --config harbour.yaml
```

Each line is documented in
[oculus_app.yaml](https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver/blob/cpp/oculus_app/config/oculus_app.yaml),
which contains the default values. Only the lines that differ are needed. Besides the settings of the sonar and of the
display, these can only be changed in the file:

| Key | Default | Effect |
|---|---|---|
| `run` | `true` | Ping as soon as the sonar is connected |
| `standby_on_exit` | `true` | Stop the pings when the application closes |
| `temperature_warn` | 35 °C | Warning above this temperature |
| `temperature_stop` | 40 °C | Standby above this temperature |
| `video_fps` | 25 | Frame rate of the video files |

## Problems

The panel stays on "Searching for a sonar"
: The broadcast of the sonar does not arrive. Check the network and the firewall as in
  [Sensor Set Up](quickstart_sensor.md#find-the-sonar-ip).

The ping rate is lower than the configured one
: Raise the network speed or reduce the size of the pings (see the tip in [Sonar settings](#sonar-settings)). At long range the travel time of the
  sound is also a limit.

Fewer images are displayed than received
: The processing takes longer than the time between two pings: the status bar shows its duration. The pings are still
  received and recorded. Switch off some steps or reduce the window.
