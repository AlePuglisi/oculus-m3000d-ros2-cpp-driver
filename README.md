# Oculus M3000d Sonar ROS2 Driver Documentation

[![Docs](https://readthedocs.org/projects/oculus-m3000d-ros2-cpp-driver/badge/?version=latest)](https://oculus-m3000d-ros2-cpp-driver.readthedocs.io)

**Full documentation: [oculus-m3000d-ros2-cpp-driver.readthedocs.io](https://oculus-m3000d-ros2-cpp-driver.readthedocs.io)**

ROS2 (Jazzy) Driver for the Blueprint Subsea Oculus M3000d Dual-Frequency Multibeam Sonar. <br/>
This driver should work with any sonar of the series M.

A C++ application that does not need ROS2 is in the [`cpp`](https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver/tree/cpp) branch: real-time view, settings, recording and custom processing of the raw images.

The purpose of this driver is to be able to retrieve raw sonar data with custom code during sensor deployment, either in a ROS2 perception-control stack, or in a custom C++ architecture for the robotic system.<br/>
It is not a substitute of the vendor application [Oculus ViewPoint V2](https://www.blueprintsubsea.com/oculus/support.php).

<p>
    <img width=1000 src=docs/assets/images/Oculus_Driver_Overview.png alt>
</p>
<p>
    <em>Fig1: ROS2 Communication architecture. The oculus_sonar node instantiate a driver client to  establish TCP/UDP communication with the hardware.
    The sonar_viewer processes the received processed echo to cartesian (fan) and polar image, while the sonar_point_cloud node publish the planar point cloud by thresholding high intensity echoes. sonar_state_estimation is a prototype using the sensor AHRS and pressure sensor to estimate sensor pose, but currently it not reliable.</em>
</p>

###  Software "Development": Updating Existing Drivers

This package is adapted and extended from the M1200d [ROS2 Driver](https://github.com/godardma/oculus_ros2/tree/main) by ENSTA Bretagne Robotics, and the underlying low level Driver [Sonar Interface](https://github.com/ENSTABretagneRobotics/oculus_driver).<br/>
The mentioned M1200d software has been updated for the M3000d using the up-to-date [Blueprint subsea](https://www.blueprintsubsea.com/) proprietary [oculus_sdk](./reference_oculus_sdk/) (kindly shared by the technical support team).<br/>

Some useful PDF documents to develop the sonar software, use the sensor and interpret the data are collected in the [docs/assets](docs/assets/) folder of this repo.

## Quick start

> [!WARNING]
> Never power the sonar out of the water: it is cooled by the water, heats up very quickly and can break.

Tested with Ubuntu 24.04, ROS2 Jazzy and CMake 3.28. On another system, use [Docker](#docker).

**1. Clone** in a ROS2 workspace:

```bash
mkdir -p ~/sonar_ws/src && cd ~/sonar_ws/src
git clone https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver.git
cd oculus-m3000d-ros2-cpp-driver
```

**2. Install the low-level library** (`colcon` does not build it: repeat this step when `oculus_driver_lib` changes):

```bash
sudo apt install -y libboost-system-dev libboost-thread-dev
cmake -S oculus_driver_lib -B oculus_driver_lib/build
cmake --build oculus_driver_lib/build -j4
sudo cmake --install oculus_driver_lib/build
```

**3. Build the ROS2 packages:**

```bash
cd ~/sonar_ws
source /opt/ros/jazzy/setup.bash
rosdep install --from-paths src/oculus-m3000d-ros2-cpp-driver/OCULUS_ROS2 --ignore-src -r -y --skip-keys oculus_driver
colcon build --packages-up-to oculus_ros2
source install/setup.bash
```

**4. Connect the sonar** by Ethernet, with the computer on the [same subnet](https://oculus-m3000d-ros2-cpp-driver.readthedocs.io/en/latest/quickstart_sensor.html), close Oculus
ViewPoint, and start the driver, the viewer and RViz:

```bash
ros2 launch oculus_ros2 oculus_ros2.launch.py
```

**5. Record** the raw data. The images can be computed again from it:

```bash
ros2 bag record /sonar/ping /sonar/oculus_ping
```

**6. Put the sonar in standby** before closing the driver, which does not stop the pings by itself:

```bash
ros2 param set /sonar/oculus_sonar run false
```

## Docker

On a Linux host, with the Docker Compose plugin:

```bash
./docker/run_linux.sh                    # builds the image the first time, then opens a shell
ros2 launch oculus_ros2 oculus_ros2.launch.py
```

See [docker/README.md](docker/README.md). The image has not yet been tested with a sonar.

## Documentation

| Page | Content |
|---|---|
| [Installation](https://oculus-m3000d-ros2-cpp-driver.readthedocs.io/en/latest/installation.html) | Detailed installation and updates |
| [Docker](https://oculus-m3000d-ros2-cpp-driver.readthedocs.io/en/latest/docker.html) | Container on Linux and Windows |
| [Sensor Set Up](https://oculus-m3000d-ros2-cpp-driver.readthedocs.io/en/latest/quickstart_sensor.html) | Wiring, network, firewall |
| [Using the Driver](https://oculus-m3000d-ros2-cpp-driver.readthedocs.io/en/latest/quickstart_driver.html) | Launch files, topics, bags, conversion to images |
| [Configuration Reference](https://oculus-m3000d-ros2-cpp-driver.readthedocs.io/en/latest/configuration.html) | Every parameter, ping rate and bandwidth |
| [Sonar Data](https://oculus-m3000d-ros2-cpp-driver.readthedocs.io/en/latest/sonar_data.html) | Messages, decoding a ping, image formation |
| [M3000d in Depth](https://oculus-m3000d-ros2-cpp-driver.readthedocs.io/en/latest/m3000d_in_depth.html) | Specifications and internal sensors |
| [Software Structure](https://oculus-m3000d-ros2-cpp-driver.readthedocs.io/en/latest/software_structure.html) | How the code works, how to extend it |
| [Troubleshooting](https://oculus-m3000d-ros2-cpp-driver.readthedocs.io/en/latest/problems.html) | Common problems and known issues |

The sources of these pages are in [docs](docs/), the vendor PDFs in [docs/assets](docs/assets/).

## Repository structure

| Folder | Content |
|---|---|
| [oculus_driver_lib](oculus_driver_lib/) | Low-level C++ library, without ROS |
| [OCULUS_ROS2](OCULUS_ROS2/) | ROS2 packages: `oculus_interfaces` (messages) and `oculus_ros2` (nodes) |
| [docker](docker/) | Docker image and scripts |
| [docs](docs/) | Documentation |
| [reference_oculus_sdk](reference_oculus_sdk/) | Vendor SDK, for reference only: not built |
