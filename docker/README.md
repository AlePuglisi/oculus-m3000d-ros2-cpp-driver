# Oculus C++ application in Docker

Ubuntu 24.04 with the C++ programs, without ROS2. For Linux hosts with Docker Engine and the Compose plugin.

```bash
./run_linux.sh              # builds the image the first time, then opens the Qt interface
./run_linux.sh viewer       # OpenCV window with a small control window
./run_linux.sh simulator    # simulated sonar: leave it running and open the interface in another terminal
./run_linux.sh --build      # rebuild after a change in the code
```

`docker/data` on the host is `/data` in the container: settings, pictures, videos and raw recordings are there.

Details and troubleshooting: [Docker section of the C++ installation page](../docs/cpp_installation.md#docker).
