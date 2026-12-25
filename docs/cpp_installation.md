# C++ Application: Installation

The [`cpp` branch](https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver/tree/cpp) contains a C++ application built
on the same low-level library as the ROS2 driver. It shows the sonar in real time, changes its settings, records, and
lets you [process the raw images](cpp_processing.md) with your own code. It does not need ROS2.

| Program | Use |
|---|---|
| `oculus_gui` | Qt window: sonar image, with the control panels on its side |
| `oculus_cv_viewer` | OpenCV window controlled from the keyboard, with an optional small Qt window for the settings |
| `oculus_simulator` | Simulated M3000d, to try the other two without hardware |

:::{note}
The application has been tested with the simulator, not yet with a real sonar. Please report problems on GitHub.
:::

## Build

Tested on Ubuntu 24.04. On another Linux distribution, use [Docker](#docker).

```bash
sudo apt install -y build-essential cmake libboost-system-dev libboost-thread-dev libopencv-dev qtbase5-dev

git clone -b cpp https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver.git oculus_cpp
cd oculus_cpp
cmake -S . -B build
cmake --build build -j4
```

The programs are in `build/oculus_app/`. The low-level library is compiled together with them: there is nothing to
install, and a library installed in `/usr/local` for the ROS2 driver is neither used nor changed. After a `git pull` or a
change in the code, run the last command again.

:::{tip}
The branch can stay next to the ROS2 one, in any folder. Inside a ROS2 workspace, `colcon` ignores it.
:::

### Options

Add them to the first `cmake` command:

| Option | Default | Effect |
|---|---|---|
| `-DOCULUS_WITH_QT=OFF` | `ON` | Build without Qt: only `oculus_cv_viewer`, with the keyboard, and the simulator |
| `-DOCULUS_QT_VERSION=6` | automatic | Force Qt 5 or Qt 6 (package `qt6-base-dev`) |
| `-DOpenCV_DIR=<folder>` | automatic | Choose between several OpenCV versions |
| `-DBUILD_TESTING=OFF` | `ON` | Do not build the tests |

By default Qt has the version used by the windows of OpenCV, because one program cannot contain both. If you force
another one, `oculus_cv_viewer` is built without its control window.

### Install

This is optional, since the programs run from the build folder:

```bash
cmake --install build --prefix ~/.local      # or: sudo cmake --install build
```

## Try it without a sonar

Start the simulator in a terminal, and a viewer in another one:

```bash
./build/oculus_app/oculus_simulator
./build/oculus_app/oculus_gui
```

The simulator answers like an M3000d connected to the same computer: it applies the settings, respects the ping rate and
the network speed, and sends an invented scene. Do not run it while a real sonar is connected.

The automatic tests use the simulator too, so close it first:

```bash
ctest --test-dir build --output-on-failure
```

## Docker

The image contains the three programs, without ROS2. It works on Linux hosts with
[Docker Engine](https://docs.docker.com/engine/install/ubuntu/) and the Compose plugin. Your user must be allowed to use
Docker (`sudo usermod -aG docker $USER`, then log in again).

From the root of the `cpp` branch:

```bash
./docker/run_linux.sh                 # builds the image the first time, then opens oculus_gui
./docker/run_linux.sh viewer          # oculus_cv_viewer
./docker/run_linux.sh simulator       # oculus_simulator: open the interface from another terminal
./docker/run_linux.sh shell           # shell in the container
./docker/run_linux.sh --build         # rebuild after a change in the code, then open oculus_gui
```

:::{note}
The steps of the Dockerfile and the programs of the image have been tested, but not yet with Docker itself. Please report
problems on GitHub.
:::

The [options of the programs](cpp_usage.md#options) go after the name, for example
`./docker/run_linux.sh gui --replay /data/oculus_recordings/sonar_20260101_120000_000.oculus`.

- `docker/data` on the host is the home folder of the container, `/data`. The settings, pictures, videos and raw data are
  there, and belong to your user.
- The container shares the network of the host: configure it as in [Sensor Set Up](quickstart_sensor.md).
- Closing the window stops the container and puts the sonar in standby.

:::{dropdown} Problems with the container

The window does not open
: Check that `echo $DISPLAY` is not empty on the host. If the message is about authorization, install `xhost` (package
  `x11-xserver-utils`) and start again: the script uses it to allow the windows of your user.

The sonar is not found
: Docker Desktop, on any system, runs the containers in a virtual machine that does not receive the broadcasts of the
  sonar. Use Docker Engine on Linux.

Without the script
: ```bash
  cd docker && mkdir -p data
  export HOST_UID=$(id -u) HOST_GID=$(id -g)
  docker compose build
  docker compose run --rm oculus_app oculus_gui
  ```
:::
