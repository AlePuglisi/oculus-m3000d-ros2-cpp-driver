# Oculus sonar C++ application (no ROS): Ubuntu 24.04 with its own OpenCV and Qt 5 packages.
# Build context: the repository root (see docker-compose.yaml), or by hand from there:
#   docker build -f docker/Dockerfile -t oculus_app .

# --- builder -----------------------------------------------------------------------------------
FROM ubuntu:24.04 AS builder

RUN apt-get update \
 && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
      build-essential cmake \
      libboost-system-dev libboost-thread-dev \
      libopencv-dev qtbase5-dev \
 && rm -rf /var/lib/apt/lists/*

WORKDIR /src
COPY CMakeLists.txt ./
COPY oculus_driver_lib oculus_driver_lib
COPY oculus_app oculus_app
RUN cmake -S . -B /tmp/build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF -DCMAKE_INSTALL_PREFIX=/opt/oculus \
 && cmake --build /tmp/build -j"$(nproc)" \
 && cmake --install /tmp/build

# --- runtime -----------------------------------------------------------------------------------
FROM ubuntu:24.04 AS runtime

# Only the libraries, not the development packages
RUN apt-get update \
 && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
      libopencv-core406t64 libopencv-imgproc406t64 libopencv-imgcodecs406t64 \
      libopencv-videoio406t64 libopencv-highgui406t64 \
      libqt5widgets5t64 \
 && rm -rf /var/lib/apt/lists/*

COPY --from=builder /opt/oculus /opt/oculus
ENV PATH=/opt/oculus/bin:$PATH

# Stop here, and not when the program starts, if a library is missing
RUN oculus_gui --help > /dev/null && oculus_cv_viewer --help > /dev/null && oculus_simulator --help > /dev/null

# Settings, pictures, videos and raw data go in the home folder, which is a folder of the host.
# The container runs with the user of the host (see docker-compose.yaml): any user can write here.
RUN mkdir -m 1777 /data
ENV HOME=/data
WORKDIR /data
CMD ["oculus_gui"]
