# Docker

The image contains Ubuntu 24.04, ROS2 Jazzy, the driver, RViz and rqt. Use it on computers without ROS2 Jazzy
(other Linux distributions, Raspberry Pi, Jetson) or to keep the host clean.

| Host | Live sonar | Replay bags, RViz |
|---|---|---|
| Linux with Docker Engine | yes | yes |
| Windows with Docker Desktop | not supported | yes, with an X server |

On Windows the container runs in a virtual machine that does not receive the UDP broadcasts of the sonar.

:::{note}
The Docker files have been checked statically, but the image has not yet been tested with a sonar.
Please report problems on GitHub.
:::

## Linux

Install [Docker Engine](https://docs.docker.com/engine/install/ubuntu/) with the Compose plugin, and allow
your user to use it (`sudo usermod -aG docker $USER`, then log in again). Configure the network of the host as
in [Sensor Set Up](quickstart_sensor.md): the container shares it.

From the repository root:

```bash
./docker/run_linux.sh
```

The first run builds the image, which downloads several GB. Then it opens a shell in the container, with ROS2 already
sourced:

```bash
ros2 launch oculus_ros2 oculus_ros2.launch.py
```

To run one command directly, or manage the container:

```bash
./docker/run_linux.sh ros2 launch oculus_ros2 oculus_ros2_basic.launch.py
./docker/run_linux.sh ros2 topic hz /sonar/ping     # from a second terminal
./docker/run_linux.sh --build                       # rebuild the image after a change in the code
./docker/run_linux.sh --stop                        # stop and remove the container
```

:::{warning}
Leaving the shell does not stop the container, and stopping the driver does not stop the sonar: it may keep
pinging. Put it in standby first (`ros2 param set /sonar/oculus_sonar run false`) or switch its power off
before taking it out of the water.
:::

## Files shared with the host

| Host | Container | Use |
|---|---|---|
| `docker/data/` | `/data` | bags and images; anything saved elsewhere is lost with the container |
| `OCULUS_ROS2/oculus_ros2/cfg/` | the installed `cfg` folder (read-only) | edit the YAML files on the host and restart the launch, without rebuilding |

The shell starts in `/data`, so bags are recorded there:

```bash
ros2 bag record /sonar/ping /sonar/oculus_ping
ros2 launch oculus_ros2 oculus_ros2_bag_saver.launch.py \
    bag_path:=/data/<bag> output_path:=/data/images
```

The container runs as root, so these files belong to root on the host. Take them back with
`sudo chown -R $USER docker/data`.

ROS2 nodes on the host, or on other computers of the network, see the topics of the container when they use the
same `ROS_DOMAIN_ID`. Set it before starting the container: `ROS_DOMAIN_ID=7 ./docker/run_linux.sh`.

## Windows

Install Docker Desktop and an X server such as [VcXsrv](https://sourceforge.net/projects/vcxsrv/). Start XLaunch
with display number 0 and *Disable access control* checked, then:

```bat
docker\run_windows.bat
```

Copy the bags to `docker\data` to find them in `/data`. For a live sonar, use a Linux computer.

## Without the scripts

```bash
cd docker
docker compose build
docker compose up -d
docker compose exec oculus_sonar /ros2_entrypoint.sh ros2 topic list
docker compose down
```

`docker compose exec` skips the image entrypoint: call `/ros2_entrypoint.sh` as above, or open `bash`, to have ROS2
sourced. Add `-f docker-compose.yaml -f docker-compose.gpu.yaml` after `docker compose` for hardware rendering;
`run_linux.sh` does it when `/dev/dri` exists.

## Problems

RViz or rqt does not open
: Check that `xhost` is installed on the host (package `x11-xserver-utils`) and that `echo $DISPLAY` is not empty,
  then start again with `run_linux.sh`. For rendering errors, try `LIBGL_ALWAYS_SOFTWARE=1 rviz2`.

The driver does not find the sonar
: Run `tcpdump -i any -n udp port 52102` in the container. If nothing appears there but it does on the host, the
  container is not on the host network (Docker Desktop also exists for Linux: use Docker Engine).

The image build fails in `rosdep` or `apt`
: These steps need Internet access. Try again with `docker compose build --no-cache`.
