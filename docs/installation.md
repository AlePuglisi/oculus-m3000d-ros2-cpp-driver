# Installation

Tested on Ubuntu 24.04 + ROS2 Jazzy. To avoid installing anything on the host, see [Docker](docker.md).

The build has two independent stages:

1. `oculus_driver_lib`, the low-level library: plain CMake, installed in `/usr/local`;
2. the ROS2 packages `oculus_interfaces` and `oculus_ros2`: built with `colcon`, linked to the installed library.

## 0) Setting up the workspace

### 1. Install and set up ROS2 Jazzy

:::{dropdown} Install and set up ROS2 Jazzy

**1.1) Install ROS2 Jazzy and source it.**
Refer to the [ROS2 documentation](https://docs.ros.org/en/jazzy/Installation/Ubuntu-Install-Debs.html)
for the step-by-step installation tutorial.

Any time you open a new terminal, source your underlay ROS environment:

```bash
# Replace ".bash" with your shell if you're not using bash
# Possible values are: setup.bash, setup.sh, setup.zsh
source /opt/ros/jazzy/setup.bash
```

To avoid doing it every time, add that command to your `~/.bashrc`:

```bash
gedit ~/.bashrc   # or your preferred text editor
```

and add the line `source /opt/ros/jazzy/setup.bash` at the end.

**1.2) Install `colcon`** (if not already installed), the build tool for ROS2:

```bash
sudo apt install python3-colcon-common-extensions
```

**1.3) Create and build a ROS2 workspace** to hold this project's packages, in your preferred directory:

```bash
mkdir sonar_ws
cd sonar_ws
mkdir src
colcon build
```

**1.4) Source your ROS2 workspace and the colcon argcomplete environment.**
As done for the ROS underlay, you need to source the overlay `setup.bash` once it is built.
Again, you can add it to your `~/.bashrc`:

```bash
source ~/sonar_ws/install/setup.bash
source /usr/share/colcon_argcomplete/hook/colcon-argcomplete.bash
```

The second line enables completion of colcon commands with the Tab key.
:::

### 2. Create the ROS2 workspace

```bash
mkdir sonar_ws && cd sonar_ws
```

### 3. Create the `src` directory and build

```bash
mkdir src
colcon build
```

### 4. Clone or copy this repo into `src`

```bash
cd src
git clone https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver.git
```

### 5. Move into the driver directory for the next steps

```bash
cd oculus-m3000d-ros2-cpp-driver
```

## 1) Install the `oculus_driver` library

### 1. Install dependencies

```bash
sudo apt-get install -y libboost-system-dev libboost-thread-dev
```

### 2. Build and install

From the repository root:

```bash
cmake -S oculus_driver_lib -B oculus_driver_lib/build
cmake --build oculus_driver_lib/build -j4
sudo cmake --install oculus_driver_lib/build
```

The build type is `Release` unless you set another one. The library goes to `/usr/local/lib` and its
headers to `/usr/local/include/oculus_driver`.

:::{dropdown} Install without root, in another folder

```bash
cmake -S oculus_driver_lib -B oculus_driver_lib/build -DCMAKE_INSTALL_PREFIX=$HOME/oculus_driver
cmake --build oculus_driver_lib/build -j4
cmake --install oculus_driver_lib/build
```

`oculus_ros2` must then find the library, both when it is built and when it runs (its executables look in
`/usr/local/lib` by default):

```bash
export CMAKE_PREFIX_PATH=$HOME/oculus_driver:$CMAKE_PREFIX_PATH
export LD_LIBRARY_PATH=$HOME/oculus_driver/lib:$LD_LIBRARY_PATH
```
:::

## 2) Build the ROS2 packages

Install the dependencies declared by the packages, then build, from the workspace root
(e.g. `~/sonar_ws`):

```bash
sudo rosdep init      # only once per computer; an error saying it already exists is fine
rosdep update
rosdep install --from-paths src/oculus-m3000d-ros2-cpp-driver/OCULUS_ROS2 \
    --ignore-src -r -y --skip-keys oculus_driver

colcon build --packages-up-to oculus_ros2
source install/setup.bash
```

`oculus_driver` is skipped because it is the library installed in the previous step, unknown to `rosdep`.

To check the installation without a sonar, list the arguments of a launch file:

```bash
ros2 launch oculus_ros2 oculus_ros2_bag_saver.launch.py --show-args
```

## 3) Update an existing installation

After a `git pull` or a change in the code:

| What changed | What to do |
|---|---|
| anything in `oculus_driver_lib` | build **and install** the library again, then rebuild `oculus_ros2` |
| code in `OCULUS_ROS2` | `colcon build --packages-up-to oculus_ros2` |
| a `.yaml` or launch file | the same `colcon build`, because these files are copied to `install/` |

:::{warning}
`colcon build` never rebuilds `oculus_driver_lib` (it contains a `COLCON_IGNORE`). Always rebuild
`oculus_ros2` after installing a new library: an executable compiled with the old headers can crash with
the new library. If colcon does not notice the change, add `--cmake-clean-first`.
:::

## Integrating new features and understanding the driver

If you want to add new features or understand the software structure, see
[Software Structure Notes](software_structure.md).
