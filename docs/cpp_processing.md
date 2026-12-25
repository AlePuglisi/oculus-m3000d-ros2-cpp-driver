# C++ Application: Processing the Raw Image

Every ping goes through a list of processing steps before it is displayed. You can switch them on and off while the sonar
is running, and add your own.

## Available steps

They run in this order, on the polar image (one row per range, one column per beam):

| Step | Key | Default | Effect |
|---|---|:-:|---|
| Remove the sonar gain | `sonar_gain` | on | Divides each row by the gain applied by the sonar, so that amplitudes can be compared |
| Compensate the distance (TVG) | `tvg` | on | Amplifies the far echoes, weakened by spreading and absorption |
| Median filter | `median` | off | Removes the speckle noise and keeps the edges |
| Gaussian smoothing | `smooth` | off | Reduces the noise and blurs the details |
| Average over time | `average` | off | Averages the last pings, for a sonar and a scene that do not move |
| Local contrast (CLAHE) | `clahe` | off | Shows the weak echoes near the strong ones |
| Custom step (example) | `custom` | off | Example to replace with your algorithm |

[Sonar Data](sonar_data.md#from-the-echo-to-the-images) explains the first two. Use them together: the distance would be
compensated twice with the TVG alone.

The steps change the display, the pictures and the videos. The raw image and the raw recording always contain the original data.

## Write your own step

Edit [CustomStep.cpp](https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver/blob/cpp/oculus_app/src/processing/CustomStep.cpp).
A step is a class with one or both of these functions:

```cpp
class CustomStep : public ProcessingStep {
public:
  CustomStep()
      : ProcessingStep("custom", "Hide the near echoes", "Help text of the check box.", false),
        distance_(addParameter("distance", "Up to [m]", "Help text of the slider.",
                               0.0, 5.0, 0.1, 0.5)) {}   // minimum, maximum, step, initial value

  // Polar image: 32-bit float, one row per range (the closest first), one column per beam
  void processPolar(cv::Mat& polar, const Ping& ping) override {
    const int rows = static_cast<int>(distance_.get() / ping.rangeResolution);
    polar.rowRange(0, std::min(rows, polar.rows)).setTo(0.0);
  }

  // Fan image: 32-bit float, in the geometry of the display. Skipped in the polar view
  void processFan(cv::Mat& fan, const Ping&, const ViewGeometry&) override {
    cv::dilate(fan, fan, cv::Mat());   // makes the small echoes easier to see
  }

private:
  StepParameter& distance_;
};
```

Then:

1. build again with `cmake --build build -j4`;
2. start the application, or [replay a recording](cpp_usage.md#replay) to work without the sonar;
3. switch the step on in the **Processing** tab. Its check box and sliders are created from the code.

`ping` gives the original data and what is needed to interpret it
([Ping.hpp](https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver/blob/cpp/oculus_app/include/oculus_app/Ping.hpp)):

| Member | Content |
|---|---|
| `raw` | Samples exactly as sent by the sonar, 8 or 16 bits. Read only |
| `rowGains` | Gain applied by the sonar to each row |
| `bearings` | Angle of each column [rad], positive to the right. The beams are **not evenly spaced** |
| `rangeResolution` | Height of a row [m]: the distance of a row is `(row + 0.5) * rangeResolution` |
| `frequency`, `gainPercent`, `soundSpeed`, `temperature`, `pressure`, `heading`, `pitch`, `roll` | State of the sonar |

Useful to know:

- **Size and type** of the image must not change. The values can have any positive scale, because the display adapts to them.
- **Memory of the previous pings**: keep it in the class, and clear it in `reset()`, called when the range, the beams or the
  frequency change.
- **Slow algorithms** are allowed: see [Threads](#threads).
- **Errors**: if a step throws an exception, it is switched off and the message is shown. The stream continues.
- **Several steps**: copy the file, give each class its own key, then add the file to
  [CMakeLists.txt](https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver/blob/cpp/oculus_app/CMakeLists.txt) and the class to
  `makeProcessingSteps()` in
  [BuiltinSteps.cpp](https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver/blob/cpp/oculus_app/src/processing/BuiltinSteps.cpp),
  which also sets the order.
- **Other libraries**: link them to `oculus_app_core` in the same CMakeLists.txt.

## Threads

```text
network thread ---(latest ping)---> processing thread ---(latest image)---> interface thread
      |                                     |
      '---(queue)---> raw data thread       '---(queue)---> pictures and video thread

command thread ---> sonar
```

- The **network** thread only receives the pings and hands them over: nothing slow runs in it.
- The **processing** thread always takes the most recent ping. If your algorithm is slow, older pings are skipped in the display
  instead of accumulating a delay.
- The **raw data** thread writes all the pings, also those skipped in the display.
- The **command** thread is the only one that sends to the sonar, so the interface never waits for its answer.
- The **interface** thread draws an image that is already complete.

In the tests, with a simulated sonar at 40 pings per second, the reception stays at 40 pings per second with an algorithm that takes
0.3 s per image, and with an interface blocked for 3 s.

## Use the stream in your own program

The windows are optional. `SonarStream` contains everything else and can feed another program, for example on a robot
without a screen:

```cpp
#include <chrono>
#include <iostream>
#include <thread>

#include "oculus_app/SonarStream.hpp"

int main() {
  oculus_app::AppConfig config;
  config.sonar.frequencyMode = 1;    // 1.2 MHz
  config.sonar.range = 10.0;         // m
  config.sonar.networkSpeed = 100;   // Mbit/s

  oculus_app::SonarStream stream(config);
  stream.setFrameCallback([&stream] {   // called by the processing thread
    const oculus_app::FramePtr frame = stream.latestFrame();
    if (!frame->newPing) return;
    double maximum = 0.0;
    cv::Point where;
    cv::minMaxLoc(frame->polar, nullptr, &maximum, nullptr, &where);   // frame->ping->raw is the original image
    std::cout << "strongest echo at " << (where.y + 0.5) * frame->ping->rangeResolution << " m, "
              << frame->ping->bearings[where.x] * 180.0 / CV_PI << " deg" << std::endl;
  });
  stream.start();
  std::this_thread::sleep_for(std::chrono::minutes(1));
  stream.stop();   // puts the sonar in standby
}
```

Save it as `oculus_app/src/my_program.cpp` and add to `oculus_app/CMakeLists.txt`:

```cmake
add_executable(my_program src/my_program.cpp)
target_link_libraries(my_program PRIVATE oculus_app_core)
```

To work with the vendor messages directly, without this application, use the library alone: see
[Low-level driver](software_structure.md#low-level-driver-oculus_driver).

## Source code

| Folder of the `cpp` branch | Content |
|---|---|
| [oculus_driver_lib](https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver/tree/cpp/oculus_driver_lib) | Low-level library, the same as in the ROS2 branch |
| [oculus_app/include](https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver/tree/cpp/oculus_app/include/oculus_app) | Documented headers: start from `SonarStream.hpp` |
| [oculus_app/src](https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver/tree/cpp/oculus_app/src) | Sources, with the steps in `processing/` and the Qt interface in `gui/` |
| [oculus_app/tools](https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver/tree/cpp/oculus_app/tools) | Simulated sonar |
| [oculus_app/tests](https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver/tree/cpp/oculus_app/tests) | Automatic tests |
