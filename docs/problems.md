# Troubleshooting and Known Issues

## Troubleshooting

The driver stops at `Connecting with the Oculus Sonar...`
: It is not receiving the status broadcasts. Check that the sonar is powered, then look for them with
  `sudo tcpdump -i any -n udp port 52102`. If they are visible, a [firewall](quickstart_sensor.md#firewall) is probably blocking them.

`connection failure`, repeated
: The status arrives but the TCP connection fails. The computer is probably on another subnet: check it with
  `ping <sonar_ip>`. Check also that ViewPoint is closed.

`cannot bind UDP port 52102`
: Another program is using the port, usually ViewPoint.

`Connection lost`, then `Connection recovered`
: The status broadcasts stopped for more than 5 s, which happens on an overloaded network. No setting can be sent to the
  sonar meanwhile. Lower `network_speed` or the traffic of the other devices.

A subscriber receives nothing
: Its QoS is probably *reliable*: use best effort (see [Topics](quickstart_driver.md#2-topics)). Check also that `run` is `true`:
  `ros2 param get /sonar/oculus_sonar run`.

`run` cannot be set to `true`
: The error message gives the reason: no subscriber on `ping`, temperature too high, or `ping_rate` set to 5.

The ping rate is lower than requested
: The output of the sonar is capped at 10 Mbit/s by default. See
  [Ping rate and bandwidth](configuration.md#ping-rate-and-bandwidth).

The driver says that `liboculus_driver` ignores `network_speed`
: An old library is installed. [Rebuild both stages](installation.md#3-update-an-existing-installation).

`The sonar version seems to be different than M3000d`
: The part number is not that of the M3000d. The message is repeated with every status, but the driver continues. Other M-series sonars should
  work, with their own frequencies and maximum ranges.

Linker warnings `libopencv_core.so.406 ... may conflict with libopencv_core.so.413`
: A second OpenCV is installed in `/usr/local`, while `cv_bridge` uses the one of Ubuntu. Mixing them can cause crashes.
  Build with the Ubuntu version:
  `colcon build --packages-select oculus_ros2 --cmake-clean-cache --cmake-args -DOpenCV_DIR=/usr/lib/$(uname -m)-linux-gnu/cmake/opencv4`

(large-images-lost)=
### Fan images are missing at long range

With the default middleware of Jazzy (Fast DDS), messages above about 0.5 MB are mostly lost between nodes, without any
error. A fan image exceeds this size at 1.2 MHz beyond about 3.5 m, with 100 pixels per meter. The pings are smaller and are
not affected.

Use the profile supplied with the package, in **every terminal** and before starting the nodes:

```bash
export FASTRTPS_DEFAULT_PROFILES_FILE=$(ros2 pkg prefix --share oculus_ros2)/cfg/fastdds_large_images.xml
```

In a test with 30 m images of 4 MB, the saver received all of them with this profile and almost none without it. The Docker image and
`oculus_ros2_bag_saver.launch.py` already use it. It only helps between nodes of the same computer. For a remote
display use `compressed_fan_image`, or reduce the images with `pixels_per_meter` or `max_fan_size_px`.

## Known issues

Pressure unit
: `/sonar/pressure` is a `sensor_msgs/FluidPressure`, which should be in pascal, but contains the value of the sonar **in bar**.
  Multiply it by 100 000.

Settings changed in standby
: With `run: false` the sonar pings briefly to confirm a new setting. With `ping_rate: 5` most changes are rejected.

Attitude
: The heading, pitch and roll of the sonar are not reliable, so `sonar_state_estimation` is only a prototype. Its launch entry is
  commented out. Its depth is not corrected for the atmospheric pressure or the sensor bias.

Sonar and IP camera together
: With an IP camera on the same Ethernet link, sonar frames were lost periodically. Limit `network_speed` so that both
  streams fit in the link. Whether a USB camera avoids the problem has not been tested.

Legacy scripts
: `oculus_subscriber_to_image.py` and `oculus_optical_flow.py` subscribe with reliable QoS, so they receive nothing from the
  current nodes.

## Ideas

- **Image filtering**: speckle noise and artifacts degrade any computer vision or learning method. A robust filter is needed
  before implementing perception algorithms.
- **Point cloud**: replace the fixed threshold with a detector adapted to the local noise level.
