# Oculus M3000d ROS 2 driver: Ubuntu 24.04 + ROS 2 Jazzy, with RViz and rqt.
# Build context: the repository root (see docker-compose.yaml), or by hand from there:
#   docker build -f docker/Dockerfile -t oculus_ros2:jazzy .

# --- deps: ROS 2 + every dependency declared in the package.xml files -------------------------
# Shared by the build and runtime stages, so the runtime has all the libraries the nodes link to.
FROM ros:jazzy AS deps

ENV DEBIAN_FRONTEND=noninteractive LANG=C.UTF-8 LC_ALL=C.UTF-8

# Only the manifests: editing the sources does not invalidate this (slow) layer
COPY OCULUS_ROS2/oculus_interfaces/package.xml /tmp/deps/oculus_interfaces/package.xml
COPY OCULUS_ROS2/oculus_ros2/package.xml       /tmp/deps/oculus_ros2/package.xml

# oculus_driver is compiled below, it has no rosdep key
RUN apt-get update \
 && apt-get install -y --no-install-recommends \
      build-essential cmake \
      libboost-system-dev libboost-thread-dev \
      ros-jazzy-rqt ros-jazzy-rqt-common-plugins ros-jazzy-rqt-reconfigure ros-jazzy-rqt-image-view \
      iproute2 iputils-ping tcpdump mesa-utils \
 && rosdep update \
 && rosdep install --from-paths /tmp/deps --ignore-src -y --skip-keys oculus_driver \
      -t buildtool -t build -t build_export -t exec \
 && rm -rf /var/lib/apt/lists/* /tmp/deps

# --- builder: low-level library, then the ROS 2 workspace -------------------------------------
FROM deps AS builder

COPY oculus_driver_lib /tmp/oculus_driver_lib
RUN cmake -S /tmp/oculus_driver_lib -B /tmp/build_driver \
      -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr/local \
 && cmake --build /tmp/build_driver -j"$(nproc)" \
 && cmake --install /tmp/build_driver \
 && ldconfig

WORKDIR /ros2_ws
COPY OCULUS_ROS2 src/OCULUS_ROS2
# One package at a time: limits the memory use on small computers (Raspberry Pi, Jetson)
RUN . /opt/ros/jazzy/setup.sh \
 && colcon build --executor sequential --cmake-args -DCMAKE_BUILD_TYPE=Release

# --- runtime ----------------------------------------------------------------------------------
FROM deps AS runtime

COPY --from=builder /usr/local/include/oculus_driver /usr/local/include/oculus_driver
COPY --from=builder /usr/local/lib /usr/local/lib
COPY --from=builder /ros2_ws/install /ros2_ws/install
RUN ldconfig

COPY docker/entrypoint.sh /ros2_entrypoint.sh
# "docker exec ... bash" does not go through the entrypoint: source ROS in interactive shells too
RUN chmod +x /ros2_entrypoint.sh \
 && printf '%s\n' 'source /opt/ros/jazzy/setup.bash' 'source /ros2_ws/install/setup.bash' >> /etc/bash.bashrc \
 && mkdir -p /data

# Large fan images between the nodes of the container (see the header of the file)
ENV FASTRTPS_DEFAULT_PROFILES_FILE=/ros2_ws/install/oculus_ros2/share/oculus_ros2/cfg/fastdds_large_images.xml

WORKDIR /data
ENTRYPOINT ["/ros2_entrypoint.sh"]
CMD ["bash"]
