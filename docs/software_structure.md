# Software Structure Notes

Software structure of the low-level C++ sonar driver and the overlay ROS2 interface.

This page explains the high-level details, such as design choices and software relations. Refer to the
comments in the source code for further details on implementation choices.

```text
sonar <--UDP/TCP--> oculus_sonar_node --ping--> sonar_viewer_node --+-- rtheta_image --> sonar_saver_node
                           |                                        '-- fan_image -----> sonar_saver_node
                           |                                                       '---> sonar_point_cloud_node
                           '--oculus_ping--> sonar_state_estimation_node
```

## Low-level driver (`oculus_driver`)

[C++ library](https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver/tree/ros2-jazzy/oculus_driver_lib), without ROS, based on Boost.Asio:

- `StatusListener` receives the UDP status broadcasts;
- `SonarClient` uses the first status to open the TCP connection, reads the messages, and reconnects when the
  connection breaks. A watchdog declares the connection lost after 5 s without status, and resets it after 10 s
  without messages;
- `SonarDriver` adds the configuration requests, standby and resume, and one list of callbacks per type of message;
- `AsyncService` runs all of this, **callbacks included**, in a single thread;
- `Recorder` and `FileReader` write and read the `.oculus` files of ViewPoint.

A callback must be short and must never wait for another message: the thread that would receive it is the one running the
callback.

The folder also contains optional [Python bindings](https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver/tree/ros2-jazzy/oculus_driver_lib/python) and test programs, built with
`-DBUILD_TESTS=ON`. They are run by hand: most need a connected sonar, `filereader_test` and `helpers_test` need a
`.oculus` file.

## `oculus_interfaces`

[Messages](https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver/tree/ros2-jazzy/OCULUS_ROS2/oculus_interfaces) equivalent to the vendor ones, described in
[Sonar Data](sonar_data.md). The two services of the package are not used by any node.

## `oculus_ros2`

[Nodes, launch files and configuration](https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver/tree/ros2-jazzy/OCULUS_ROS2/oculus_ros2). The parameters of
each node are in the [Configuration Reference](configuration.md).

### `conversions.hpp`

[Conversions](https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver/blob/ros2-jazzy/OCULUS_ROS2/oculus_ros2/include/oculus_ros2/conversions.hpp) from the messages of
the library to the ROS2 messages.

### `oculus_sonar_node`

([oculus_sonar_node.hpp](https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver/blob/ros2-jazzy/OCULUS_ROS2/oculus_ros2/include/oculus_ros2/oculus_sonar_node.hpp))

This node connects to the sonar, sends the configuration built from its parameters, publishes every ping, and puts the
sonar in standby when it overheats.

**Two threads.** The ROS2 executor runs the parameter callbacks, the thread of the library runs the ping and status
callbacks. While a parameter is being set, the executor waits for the library thread to receive the answer of the
sonar. The library thread must therefore never wait for the executor, nor access ROS2 parameters: that would be a
deadlock. It only writes atomics and a small state protected by a mutex, never held during a request.

**The sonar decides.** A parameter change follows this path:

1. `setConfigCallback` checks the value;
2. `sendParamToSonar` sends the last confirmed configuration with that single change, and waits for a ping made with it;
3. the answer is compared with the request, and the change is rejected if they differ;
4. ten times per second, `syncRosParameters` copies to the ROS2 parameters what the sonar really uses.

The sonar does not report `ping_rate` and `network_speed` reliably. The library remembers the requested values, and
sends them again after a reconnection.

**Adding a parameter.** Declare it in the tables of `namespace params`, add it to `dynamic_parameters_names_` (its order is the
order of the initial configuration), then handle it in `updateLocalParameters` and `sendParamToSonar`.

### `sonar_viewer_node`

([sonar_viewer_node.hpp](https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver/blob/ros2-jazzy/OCULUS_ROS2/oculus_ros2/include/oculus_ros2/sonar_viewer_node.hpp))

Computes the polar and Cartesian images from the raw pings. The processing steps are explained in
[From the echo to the images](sonar_data.md#from-the-echo-to-the-images). Nothing is computed for a topic without
subscribers.

### `sonar_point_cloud_node`

([sonar_point_cloud_node.hpp](https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver/blob/ros2-jazzy/OCULUS_ROS2/oculus_ros2/include/oculus_ros2/sonar_point_cloud_node.hpp))

This node publishes a point cloud computed from the cartesian sonar image. The points are selected as
the ones with a pixel intensity (echo intensity) higher than a user-specified threshold. Due to the
acoustic image formation model, this naive solution forms a point cloud in the sonar zero-elevation
plane (where the sonar frustum is projected). The scale of the image is checked against the range of the latest ping, because
the viewer reduces its resolution at long range.

### `sonar_state_estimation_node`

([sonar_state_estimation_node.hpp](https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver/blob/ros2-jazzy/OCULUS_ROS2/oculus_ros2/include/oculus_ros2/sonar_state_estimation_node.hpp))

This node exploits the proprioceptive sonar information (depth and orientation) coming from the depth
sensor and the AHRS.

After reading the sensors, the pose (depth position + orientation) is published as a ROS transform
frame (TF). This allows visualizing the sonar frame in rviz2 (a 3D textured model and a sensor URDF
description are defined in the package).

:::{note}
This node is a prototype and is currently not reliable (see
[M3000d in Depth](m3000d_in_depth.md)).
:::

### `sonar_saver_node`

([sonar_saver_node.hpp](https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver/blob/ros2-jazzy/OCULUS_ROS2/oculus_ros2/include/oculus_ros2/sonar_saver_node.hpp))

Saves **all** the images it receives as 16-bit PNG files. See
[Convert a bag to images](quickstart_driver.md#convert-a-bag-to-images).
