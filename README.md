# Oculus M3000d Sonar C++ Application (without ROS2)

[![Docs](https://readthedocs.org/projects/oculus-m3000d-ros2-cpp-driver/badge/?version=latest)](https://oculus-m3000d-ros2-cpp-driver.readthedocs.io)

C++ application for the Blueprint Subsea Oculus M3000d Dual-Frequency Multibeam Sonar. It should work with any sonar of the series M.

It shows the sonar in real time, changes its settings and records, like the vendor application
[Oculus ViewPoint V2](https://www.blueprintsubsea.com/oculus/support.php), but gives full access to the raw images: you can
add your own computer vision or processing steps in C++. It is not a substitute of the vendor application.

> [!NOTE]
> This is the `cpp` branch. The ROS2 (Jazzy) driver is in the
> [`ros2-jazzy`](https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver/tree/ros2-jazzy) branch.

<p>
    <img width=1000 src=docs/assets/images/cpp_gui.png alt="oculus_gui: sonar image and control panels">
</p>
<p>
    <em>Fig1: oculus_gui connected to the simulated sonar (invented scene).</em>
</p>

- Qt interface, or an OpenCV window controlled from the keyboard with an optional small settings window
- Measured ping rate, bandwidth and range; grid with the distances in metres
- Save the image with its raw data, record a video, record and replay the raw pings
- Processing steps on the raw polar image and on the fan image, with an example to modify
- Reception, processing, recording and interface run in separate threads: a slow algorithm or window does not slow down the sonar
- Simulated sonar, to try everything without hardware

## Quick start

> [!WARNING]
> Never power the sonar out of the water: it is cooled by the water, heats up very quickly and can break.

Tested on Ubuntu 24.04 with the simulator, not yet with a real sonar. On another system, use [Docker](#docker).

**1. Build**

```bash
sudo apt install -y build-essential cmake libboost-system-dev libboost-thread-dev libopencv-dev qtbase5-dev

git clone -b cpp https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver.git oculus_cpp
cd oculus_cpp
cmake -S . -B build
cmake --build build -j4
```

**2. Try it without a sonar**: start the simulator, then a viewer in another terminal.

```bash
./build/oculus_app/oculus_simulator
./build/oculus_app/oculus_gui           # or oculus_cv_viewer
```

**3. Use it with the sonar**: close the simulator, Oculus ViewPoint and the ROS2 driver, connect the sonar by Ethernet with the computer on the
[same subnet](docs/quickstart_sensor.md), and start the viewer. The sonar is found automatically and starts pinging; add
`--standby` to start it yourself. It goes to standby when the application closes.

**4. Add your algorithm** in [CustomStep.cpp](oculus_app/src/processing/CustomStep.cpp), build again, and switch it on in the *Processing* tab.

## Docker

On a Linux host, with the Docker Compose plugin:

```bash
./docker/run_linux.sh                    # builds the image the first time, then opens oculus_gui
./docker/run_linux.sh --help             # OpenCV viewer, simulator, shell
```

See [docker/README.md](docker/README.md).

## Documentation

| Page | Content |
|---|---|
| [Installation](docs/cpp_installation.md) | Build, options, simulator, Docker |
| [Usage](docs/cpp_usage.md) | Interface, keys, settings, recording, replay, configuration file |
| [Processing the raw image](docs/cpp_processing.md) | Your own processing steps, threads, use in another program |
| [Sensor set up](docs/quickstart_sensor.md) | Wiring, network, firewall |
| [Sonar data](docs/sonar_data.md) | Content of a ping, image formation |
| [M3000d in depth](docs/m3000d_in_depth.md) | Specifications and internal sensors |

The pages are also on [Read the Docs](https://oculus-m3000d-ros2-cpp-driver.readthedocs.io), with those of the ROS2 driver.

## Repository structure

| Folder | Content |
|---|---|
| [oculus_app](oculus_app/) | The application: `include`, `src`, `config`, `tools` (simulator) and `tests` |
| [oculus_driver_lib](oculus_driver_lib/) | Low-level C++ library, the same as in the ROS2 branch |
| [docker](docker/) | Docker image and script |
| [docs](docs/) | Documentation, vendor PDFs in [docs/assets](docs/assets/) |
| [reference_oculus_sdk](reference_oculus_sdk/) | Vendor SDK, for reference only: not built |

## Origin and license

The low-level library is adapted from the [Oculus driver](https://github.com/ENSTABretagneRobotics/oculus_driver) of ENSTA Bretagne Robotics
and updated for the M3000d with the up-to-date [Blueprint Subsea](https://www.blueprintsubsea.com/) proprietary
[oculus_sdk](./reference_oculus_sdk/) (kindly shared by the technical support team).

The files of `oculus_app` are under the [MIT license](LICENSE). The source files of `oculus_driver_lib` carry the GPLv3 notice of
the original driver, so the compiled programs, which contain both, must be distributed under the terms of the GPLv3.
