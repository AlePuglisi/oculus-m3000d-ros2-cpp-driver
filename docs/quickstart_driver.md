# Quick Start: Using the Driver

Before starting, connect the sonar as described in [Sensor Set Up](quickstart_sensor.md).

:::{warning}
The sonar must be underwater whenever it is powered. It keeps its last configuration and may ping as soon as it
is switched on, even if the driver is not running.
:::

:::{important}
Close Oculus ViewPoint first: the sonar cannot serve ViewPoint and the driver at the same time.
:::

## 1) Start the driver

Choose the launch file that starts what you need:

| Launch file | Driver | Viewer | Point cloud | RViz |
|---|:-:|:-:|:-:|:-:|
| `oculus_ros2_basic.launch.py` | x | x | | |
| `oculus_ros2.launch.py` | x | x | | x |
| `oculus_ros2_full.launch.py` | x | x | x | x, with the 3D model of the sonar |
| `oculus_ros2_bag.launch.py` | x | x | x | x, [replaying a bag](#replay-a-bag) |
| `oculus_ros2_bag_saver.launch.py` | | x | | [converts a bag to images](#convert-a-bag-to-images) |

```bash
ros2 launch oculus_ros2 oculus_ros2_basic.launch.py
```

The nodes run in the `sonar` namespace, with the parameters of the YAML files (see
[Configuration Reference](configuration.md)).

To run the driver alone:

```bash
ros2 run oculus_ros2 oculus_sonar_node --ros-args -r __ns:=/sonar \
    --params-file $(ros2 pkg prefix --share oculus_ros2)/cfg/oculus_sonar.yaml
```

Without these options the topics have no namespace (`/ping`) and the parameters take the defaults of the code.

## 2) Topics

| Topic | Type | Content |
|---|---|---|
| `/sonar/ping` | `oculus_interfaces/Ping` | Raw echo image, bearings and settings of each ping. **The topic to record** |
| `/sonar/oculus_ping` | `oculus_interfaces/OculusPing2` | Metadata only (light): attitude, sonar clock, complete fire configuration |
| `/sonar/status` | `oculus_interfaces/OculusStatus` | Device, network, firmware and temperatures, about 1 Hz |
| `/sonar/temperature` | `sensor_msgs/Temperature` | External temperature [°C] |
| `/sonar/pressure` | `sensor_msgs/FluidPressure` | External pressure, **in bar** (see [Known issues](problems.md#known-issues)) |
| `/sonar/rtheta_image` | `sensor_msgs/Image` | Polar image, 16 bits: one row per range, one column per beam |
| `/sonar/fan_image` | `sensor_msgs/Image` | Cartesian (fan) image, 16 bits |
| `/sonar/compressed_rtheta_image` | `sensor_msgs/CompressedImage` | Polar image, PNG or JPEG |
| `/sonar/compressed_fan_image` | `sensor_msgs/CompressedImage` | Fan image, 8-bit JPEG, for remote display |
| `/sonar/sonar_point_cloud` | `sensor_msgs/PointCloud2` | Points above the intensity threshold |

All of them use **best effort** QoS with depth 1, to sustain the ping rate. A subscriber with the default reliable QoS
receives nothing. In Python:

```python
from rclpy.qos import qos_profile_sensor_data
self.create_subscription(Ping, "/sonar/ping", self.callback, qos_profile_sensor_data)
```

In RViz, set the *Reliability Policy* of the display to *Best Effort*.

The viewer computes only the images that somebody subscribes to.

## 3) Change the settings while running

```bash
ros2 param set /sonar/oculus_sonar range 3.0
ros2 param set /sonar/oculus_sonar frequency_mode 1
ros2 param set /sonar/sonar_viewer pixels_per_meter 150.0
```

Or graphically: start `rqt`, open `Plugins > Configuration > Dynamic Reconfigure` and select the node. Read the
[rules when changing a parameter](configuration.md#rules-when-changing-a-parameter) of the driver.

## 4) Stop and restart pinging

```bash
ros2 param set /sonar/oculus_sonar run false     # standby
ros2 param set /sonar/oculus_sonar run true      # needs a subscriber on /sonar/ping
```

With `run: true` the sonar pings as soon as the driver is connected, even without subscribers. It does **not** stop when
the subscribers leave, nor when the driver is closed: put it in standby before closing the driver.

## 5) Record and process data

### Record a bag

```bash
ros2 bag record /sonar/ping /sonar/oculus_ping /sonar/status
```

The images and the point cloud can be computed again from `/sonar/ping`, so there is no need to record them:

:::{caution}
The fan images and the point clouds are far heavier than the pings. Recording every topic (`-a`) produces extremely
large bags. It also makes the viewer compute all its images.
:::

Note the salinity and the `stamp_source` used: they cannot be corrected easily afterwards.

### Replay a bag

```bash
ros2 launch oculus_ros2 oculus_ros2_bag.launch.py bag_path:=<absolute_path_to_bag>
```

This plays the bag in a loop with the viewer, the point cloud node and RViz. The new images and points are published on
`/sonar/fan_image/now`, `/sonar/rtheta_image/now` and `/sonar/sonar_point_cloud/now`, so they do not mix with
topics recorded in the bag. It is a good template for your own processing.

This launch file also starts the driver, which waits for a sonar: disconnect the sonar while replaying, or its live pings mix
with those of the bag. To replay with the viewer only:

```bash
ros2 run oculus_ros2 sonar_viewer_node --ros-args -r __ns:=/sonar      # terminal 1
ros2 bag play <bag>                                                    # terminal 2
```

(convert-a-bag-to-images)=
### Convert a bag to images

```bash
ros2 launch oculus_ros2 oculus_ros2_bag_saver.launch.py \
    bag_path:=<absolute_path_to_bag> output_path:=<output_directory>
```

The bag must contain `/sonar/ping`. It is played once, and each ping gives two 16-bit PNG images named after its stamp,
`<seconds>_<nanoseconds>.png`:

```text
<output_path>/<bag name>/sonar/
├── polar/
└── cartesian/
```

Without `output_path`, the images go to the directory set in `sonar_saver.yaml`. Stop the launch with Ctrl-C when the
playback is finished.

:::{warning}
Converting the same bag again deletes its previous `sonar/` folder.
:::

:::{note}
The nanoseconds are not padded with zeros: sort the images by numeric value, not by file name.
:::

### Convert a ViewPoint recording to a bag

`.oculus` files recorded with Oculus ViewPoint can be converted with a script that needs the
[Python bindings](https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver/tree/ros2-jazzy/oculus_driver_lib/python) of the library:

```bash
ros2 run oculus_ros2 oculus_to_rosbag.py <file.oculus> <destination_dir> --topicname /sonar/ping
```
