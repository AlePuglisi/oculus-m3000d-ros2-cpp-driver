#!/bin/bash
# Source ROS 2 and the driver workspace, then run the command given to the container.
set -e
source /opt/ros/jazzy/setup.bash
source /ros2_ws/install/setup.bash
exec "$@"
