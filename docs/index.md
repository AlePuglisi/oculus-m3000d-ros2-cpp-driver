# Oculus M3000d Sonar ROS2 Driver

ROS2 (Jazzy) driver for the Blueprint Subsea Oculus M3000d dual-frequency multibeam sonar.
This driver should work with any sonar of the M series.

A [C++ application](cpp_installation.md), which does not need ROS2, is available in the
[`cpp` branch](https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver/tree/cpp): real-time view, settings, recording and
custom processing of the raw images. Both are built on the same low-level library,
[`oculus_driver_lib`](software_structure.md#low-level-driver-oculus_driver).

The purpose of this driver is to retrieve raw sonar data with custom code during sensor deployment,
either in a ROS2 perception-control stack, or in a custom C++ architecture for the robotic system.
It is not a substitute for the vendor application
[Oculus ViewPoint V2](https://www.blueprintsubsea.com/oculus/support.php).

```{figure} assets/images/Oculus_Driver_Overview.png
:width: 100%
:alt: ROS2 communication architecture

Fig. 1: ROS2 communication architecture. The `oculus_sonar` node instantiates a driver client to
establish TCP/UDP communication with the hardware. The `sonar_viewer` node converts the received echo
to a cartesian (fan) image and a polar image, while the `sonar_point_cloud` node publishes the planar
point cloud by thresholding high-intensity echoes. `sonar_state_estimation` is a prototype that uses the
sensor AHRS and pressure sensor to estimate the sensor pose, but it is currently not reliable.
```

## Software "Development": Updating Existing Drivers

This package is adapted and extended from the M1200d
[ROS2 driver](https://github.com/godardma/oculus_ros2/tree/main) by ENSTA Bretagne Robotics, and the
underlying low-level driver [Sonar Interface](https://github.com/ENSTABretagneRobotics/oculus_driver).

The M1200d software has been updated for the M3000d using the up-to-date
[Blueprint Subsea](https://www.blueprintsubsea.com/) proprietary
[oculus_sdk](https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver/tree/ros2-jazzy/reference_oculus_sdk)
(kindly shared by the technical support team).

Some useful PDF documents to develop the sonar software, use the sensor and interpret the data are
collected in the
[assets](https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver/tree/ros2-jazzy/docs/assets) folder of the repository.

## Requirements

Developed, built and tested with:

* Ubuntu 24.04 LTS
* ROS2 Jazzy
* CMake 3.28.3

On other systems, use the [Docker image](docker.md). The [C++ application](cpp_installation.md) has its own requirements and image.

## Where to start

| I want to... | Page |
|---|---|
| install the driver on Ubuntu 24.04 | [Installation](installation.md) |
| run it in a container | [Docker](docker.md) |
| connect the sonar to the computer | [Sensor Set Up](quickstart_sensor.md) |
| start the driver, record and replay data | [Using the Driver](quickstart_driver.md) |
| know what a parameter does | [Configuration Reference](configuration.md) |
| decode the messages | [Sonar Data](sonar_data.md) |
| modify the code | [Software Structure](software_structure.md) |
| solve a problem | [Troubleshooting and Known Issues](problems.md) |
| **use the sonar without ROS2** | [C++ application](cpp_installation.md) |
| apply my own algorithm to the raw images, in C++ | [Processing the Raw Image](cpp_processing.md) |

## Repository structure

Branch `ros2-jazzy`:

```text
oculus-m3000d-ros2-cpp-driver/
├── oculus_driver_lib/       # Low-level C++ library (no ROS), built with plain CMake
├── OCULUS_ROS2/
│   ├── oculus_interfaces/   # ROS2 messages and services
│   └── oculus_ros2/         # ROS2 nodes, launch files, configuration, URDF
├── docker/                  # Docker image and launch scripts
├── docs/                    # Sources of this documentation, vendor PDFs in docs/assets
└── reference_oculus_sdk/    # Vendor SDK, reference only: never built
```

In the branch `cpp`, `oculus_app/` (the [C++ application](cpp_processing.md#source-code)) replaces `OCULUS_ROS2/`, and `docker/` contains its own image.

```{toctree}
:maxdepth: 2
:caption: Contents

installation
docker
quickstart_sensor
quickstart_driver
configuration
sonar_data
m3000d_in_depth
software_structure
problems
```

```{toctree}
:maxdepth: 2
:caption: C++ (without ROS2)

cpp_installation
cpp_usage
cpp_processing
```

```{toctree}
:caption: Links

GitHub Repo <https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver>
```
