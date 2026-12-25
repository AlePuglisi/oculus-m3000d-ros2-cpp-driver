# Oculus Sonar in Docker

Ubuntu 24.04, ROS2 Jazzy, the driver, RViz and rqt in one image. Live sonar on Linux hosts, bag replay also on Windows.

```bash
./run_linux.sh                                                        # build if needed, open a shell
./run_linux.sh ros2 launch oculus_ros2 oculus_ros2_basic.launch.py    # run one command
./run_linux.sh --build                                                # rebuild after a change in the code
./run_linux.sh --stop                                                 # stop and remove the container
```

- `docker/data` on the host is `/data` in the container: save bags and images there.
- The YAML files of `OCULUS_ROS2/oculus_ros2/cfg` are mounted: edit them on the host and restart the launch.
- Stopping the container does not stop the sonar. First run `ros2 param set /sonar/oculus_sonar run false`.

The image has not yet been tested with a sonar. Network setup, Windows, manual commands and troubleshooting:
[Docker page of the documentation](https://oculus-m3000d-ros2-cpp-driver.readthedocs.io/en/latest/docker.html)
([source](../docs/docker.md)).
