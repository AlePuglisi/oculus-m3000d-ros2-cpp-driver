# oculus_app

C++ application on top of [oculus_driver_lib](../oculus_driver_lib/), without ROS. Build it from the root of the repository, which
also compiles the library:

```bash
sudo apt install -y build-essential cmake libboost-system-dev libboost-thread-dev libopencv-dev qtbase5-dev
cmake -S . -B build
cmake --build build -j4
```

| Program (in `build/oculus_app/`) | Use |
|---|---|
| `oculus_gui` | Qt window with the image and the control panels |
| `oculus_cv_viewer` | OpenCV window, with an optional Qt window for the settings |
| `oculus_simulator` | Simulated M3000d on this computer |

Run them with `--help` for the options and the keys. [Usage](../docs/cpp_usage.md) describes them in detail.

## Where to look

| Path | Content |
|---|---|
| `src/processing/CustomStep.cpp` | **Your algorithm goes here** ([guide](../docs/cpp_processing.md)) |
| `src/processing/BuiltinSteps.cpp` | Other steps, and the order in which they run |
| `include/oculus_app/SonarStream.hpp` | The application without windows, and its threads |
| `include/oculus_app/LiveSonar.hpp` | Connection, settings, standby, temperature protection |
| `include/oculus_app/Ping.hpp` | Decoded ping: raw image, bearings, gains, attitude |
| `config/oculus_app.yaml` | All the settings with their default values |
| `src/main_gui.cpp`, `src/main_cv_viewer.cpp`, `src/gui/` | The two interfaces |
| `tools/` | Simulated sonar |

## Tests

They use the simulator on this computer: no sonar is needed, and none should be connected.

```bash
ctest --test-dir build --output-on-failure        # everything, about one minute
ctest --test-dir build -R core                    # one of them: core, stream, slow, broken, lost, gui
```

After adding a setting or a processing step, update the default configuration, which the `core` test compares with the code:

```bash
./build/oculus_app/oculus_gui --config /dev/null --save-config oculus_app/config/oculus_app.yaml
```
