# Sonar Data Brief Description

Preliminary notes on how the Oculus M3000d sonar generates the acoustic image readings and how they are
stored in the ROS2 driver. To read more about the data structure definitions, see the official
[documentation file](./assets/NT-148-D00527-06_Oculus_Data_Structure_Definitions.pdf).

## Oculus network communication

As described in the SDK
[documentation file](./assets/NT-148-D00527-06_Oculus_Data_Structure_Definitions.pdf),
the sensor communicates with the processor (computer or embedded system) over both UDP and TCP.

**UDP socket (port 52102)**
: Status message broadcast by the sonar at about 1 Hz, with its IP address and health information. The driver
  uses the first one to find the sonar, then monitors them to detect a lost connection.

**TCP socket (port 52100)**
: Channel for the configuration requests (*fire messages*) and the ping results. After a request the sonar pings by
  itself at the requested rate, until a request puts it in standby. In standby it sends short *dummy* messages, which keep
  the connection alive.

The sonar does not confirm a request directly. Each ping contains the configuration it was made with: the driver
waits for a ping that matches the request.

## Messages

The vendor structures are defined in
[`Oculus.h`](https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver/blob/ros2-jazzy/oculus_driver_lib/include/oculus_driver/Oculus.h) and wrapped by
[`OculusMessage.h`](https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver/blob/ros2-jazzy/oculus_driver_lib/include/oculus_driver/OculusMessage.h).
The ROS2 messages are in the
[`oculus_interfaces`](https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver/tree/ros2-jazzy/OCULUS_ROS2/oculus_interfaces/msg) package, where every field is
commented:

[`Ping`](https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver/blob/ros2-jazzy/OCULUS_ROS2/oculus_interfaces/msg/Ping.msg) on `/sonar/ping`
: The echo image and what is needed to interpret it: bearings, range resolution, sample size, gains, speed of sound.

[`OculusPing2`](https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver/blob/ros2-jazzy/OCULUS_ROS2/oculus_interfaces/msg/OculusPing2.msg) on `/sonar/oculus_ping`
: All the metadata of the same ping, without the image. Only here: heading, pitch and roll [°], the ping start time in
  seconds since the sonar was powered (microsecond resolution), and the complete fire configuration used by the sonar.

[`OculusStatus`](https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver/blob/ros2-jazzy/OCULUS_ROS2/oculus_interfaces/msg/OculusStatus.msg) on `/sonar/status`
: Content of the UDP status: device and part number, IP and MAC addresses, firmware versions, eight internal temperatures
  and the pressure.

`Ping` and `OculusPing2` of the same ping have the same `header.stamp` and `ping_id`.

:::{note}
At 3 MHz the sonar works with gains between 40 and 100 %. A request `g` is applied, and reported in these messages, as
`40 + 0.6 g`: a `gain_percent` parameter of 50 gives pings with a gain of 70. The ROS2 parameter keeps the requested
value.
:::

## Decoding a ping

`ping_data` holds the **whole network message**, not only the image: header, bearings, then the image in its last
`n_ranges * step` bytes. The image has one row per range, from the closest to the farthest, and each row is:

```text
| gain (uint32, only if has_gains) | beam 0 | beam 1 | ... | beam n_beams-1 |
```

with `sample_size` bytes per beam (1 or 2). All values are little-endian. In Python:

```python
import numpy as np

def decode(ping):
    """Return the image (n_ranges x n_beams), the bearings [rad] and the ranges [m]."""
    data = np.frombuffer(bytes(ping.ping_data), dtype=np.uint8)
    rows = data[-ping.n_ranges * ping.step:].reshape(ping.n_ranges, ping.step)
    image = rows[:, 4:] if ping.has_gains else rows
    image = image.copy().view("<u2" if ping.sample_size == 2 else np.uint8).astype(np.float32)
    if ping.has_gains:                                   # undo the gain applied by the sonar
        gains = rows[:, :4].copy().view("<u4").astype(np.float32)
        image /= np.sqrt(np.maximum(gains, 1.0))
    bearings = np.deg2rad(np.array(ping.bearings) * 0.01)
    ranges = np.arange(ping.n_ranges) * ping.range_resolution
    return image, bearings, ranges
```

The beams are **not evenly spaced**: always use `bearings`, never a linear interpolation between the extremes. They are
positive to the right of the sonar.

## From the echo to the images

A multibeam sonar emits one pulse and listens to the echoes. The delay of an echo gives its range, and combining the
signals of the receivers (beamforming) gives its bearing. The result is a matrix of intensities, range by bearing.
The **elevation is lost**: everything inside the vertical aperture (20° for the M3000d) at the same range and bearing
falls on the same pixel.

The `sonar_viewer` node then applies these steps:

1. **Remove the sonar gain** (`remove_agc`): the sonar amplifies each range line differently (automatic gain control) and
   sends the gain with the line. Each line is divided by its square root.
2. **Compensate the transmission loss** (`apply_tvg`): the echo weakens with range `r` because of spreading and absorption.
   Each line is multiplied by the inverse of the loss `10 log10(r) + 2 α r` [dB], with α = 0.4 dB/m. The factor 10
   was chosen because it fits the data better than the theoretical 40, probably because the sonar already compensates a
   part of the loss. Beyond 2.5 m the correction is constant, to avoid amplifying noise.
3. **Apply the constant `gain`** and convert to 16 bits. This is the polar image, `rtheta_image`.
4. **Project to Cartesian coordinates**: each pixel of `fan_image` is interpolated from the four closest samples of the
   polar image.

`sonar_point_cloud` keeps the pixels of the fan image above a threshold. The points are in the `sonar` frame, with x
forward, y to the right and z = 0, since the elevation is unknown.
