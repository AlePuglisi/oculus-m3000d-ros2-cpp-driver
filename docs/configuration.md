# Configuration Reference

Every node is configured with ROS2 parameters. The launch files read the initial values from the YAML files in
[`OCULUS_ROS2/oculus_ros2/cfg`](https://github.com/AlePuglisi/oculus-m3000d-ros2-cpp-driver/tree/ros2-jazzy/OCULUS_ROS2/oculus_ros2/cfg).
A node started with `ros2 run` and no `--params-file` uses the defaults of the code instead, which differ in places.

To change a value:

- **permanently**: edit the YAML and run `colcon build` again, or keep your own copy and pass it with
  `--ros-args --params-file my_config.yaml`;
- **while running**: `ros2 param set <node> <parameter> <value>`, or the rqt plugin
  `Plugins > Configuration > Dynamic Reconfigure`.

## `oculus_sonar`: the driver

File `oculus_sonar.yaml`, node `/sonar/oculus_sonar`.

### Acquisition

| Parameter | Values | Default | YAML | Meaning |
|---|---|---|---|---|
| `run` | bool | `true` | `true` | `false` puts the sonar in standby |
| `frequency_mode` | 1, 2 | 2 | 2 | 1: 1.2 MHz, wide aperture, up to 30 m. 2: 3.0 MHz, narrow aperture, up to 5 m |
| `range` | 0.3 to 30 m | 5.0 | 5.0 | Imaged range |
| `ping_rate` | 0 to 5 | 0 | 0 | Maximum rate. 0: 10 Hz, 1: 15 Hz, 2: 40 Hz, 3: 5 Hz, 4: 2 Hz, 5: standby |
| `nbeams` | 0, 1 | 1 | 1 | 0: 256 beams, 1: 512 beams |
| `bit_depth` | 8, 16 | 16 | 16 | Bits per sample |
| `network_speed` | 0 to 255 Mbit/s | 10 | 10 | Cap on the sonar output; 0 or 255: no cap |
| `gain_percent` | 0.1 to 100 % | 50 | 50 | Gain applied in the sonar |
| `gamma_correction` | 1 to 255 | 153 | 127 | 255: gamma 1.0, 127: gamma 0.5 |
| `gain_assist` | bool | `false` | `false` | Automatic gain, only in `frequency_mode` 1, unreliable |

### Speed of sound

| Parameter | Values | Default | Meaning |
|---|---|---|---|
| `use_salinity` | bool | `true` | The sonar computes the speed of sound from `salinity`, pressure and temperature |
| `salinity` | 0 to 100 ppt | 0 | 0: fresh water, about 35: sea water |
| `sound_speed` | 0, or 1400 to 1600 m/s | 0 | Fixed value, used only when `use_salinity` is `false` |

:::{important}
Set `salinity` for every deployment. The wrong water type biases all the ranges by 2-3 %.
:::

To impose a value, set `sound_speed` first and then `use_salinity` to `false`. The sonar can take several seconds to
confirm a change of these parameters.

### Read at startup only

| Parameter | Default | YAML | Meaning |
|---|---|---|---|
| `frame_id` | `sonar` | `sonar` | Frame of the published messages |
| `temperature_warn` | 30 °C | 35 °C | Warning above this temperature |
| `temperature_stop` | 35 °C | 40 °C | Forced standby above this temperature |
| `stamp_source` | `host_receive` | `host_receive` | Origin of the ping stamps, see below |
| `stamp_window` | 100 | 100 | Pings used by `sonar_clock` |
| `time_offset_s` | 0 | 0 | Constant added to the ping stamps [s] |

`stamp_source` selects how `header.stamp` of the pings is made:

- `host_receive`: the time at which the ping starts to arrive at the computer. It includes the processing and
  network delays, with a jitter of tens of milliseconds.
- `sonar_clock`: the start time measured by the sonar clock, converted to computer time with the smallest delay seen in
  the last `stamp_window` pings. It removes the jitter; prefer it to fuse the sonar with other sensors. The
  remaining constant delay can be compensated with `time_offset_s`.

`switch_scientific_data_mode`, `set_gain_boost` and `set_transmit_boost` exist but are not implemented: `true` is rejected.

### Rules when changing a parameter

- **Set one parameter at a time.** A request with several parameters is rejected.
- The call returns only when the sonar has confirmed the value, after 10 s at most. If the sonar does not accept it, the
  request fails and the old value stays.
- If the sonar changes a setting by itself, the ROS2 parameter follows and a warning is logged.
- Turn `gain_assist` off before changing `frequency_mode`.
- `run: true` is accepted only if a node subscribes to `ping`, the sonar is not too hot, and `ping_rate` is not 5.
- After an overheating stop, `run` is `false`: set it to `true` yourself once the sonar has cooled down.
- Set `ping_rate` below 5 before changing the other acquisition parameters: they are not confirmed in that standby.
- With `run: false`, a parameter change wakes the sonar for a few pings, to confirm it. **Do not change parameters out
  of the water.**

(ping-rate-and-bandwidth)=
### Ping rate and bandwidth

`ping_rate` is only a maximum. The real rate is often limited by `network_speed`, because the sonar slows down until its
output fits the cap. A ping weighs about

```{math}
\text{size} \approx 2048 + n_\text{ranges} \times (n_\text{beams} \times \text{bytes per sample} + 4)\ \text{bytes}
```

and the rate cannot exceed `network_speed` / size. For example, a ping of 264 kB with the default cap of 10 Mbit/s
takes 0.21 s to arrive: less than 5 Hz, whatever `ping_rate` is.

To go faster, in order of preference: raise `network_speed` if the link allows it, set `bit_depth` to 8 (half the size,
weak echoes lose detail), set `nbeams` to 0 (half the size, half the beams). Keep a cap when the link is shared with
a camera, or when it is slow (tether, DSL extender).

Measure your own setup with a connected sonar:

```bash
ros2 topic hz /sonar/ping
ros2 topic bw /sonar/ping                                # in bytes/s: multiply by 8 for bit/s
ros2 run oculus_ros2 ping_size_sweep --ros-args -p network_speeds:="[10, 100]" -p output_csv:=$HOME/sweep.csv
ros2 run oculus_ros2 plot_ping_size_sweep.py $HOME/sweep.csv
```

`ping_size_sweep` steps the running driver through its configurations and restores the initial one at the end. The
full sweep is long: shorten it with `duration_s`, `frequency_modes`, `nbeams`, `bit_depths`, `ranges_low_m` and
`ranges_high_m`. Without `output_csv` it writes a dated file in the current directory.

## `sonar_viewer`: polar and fan images

File `sonar_viewer.yaml`.

| Parameter | Default | YAML | Meaning |
|---|---|---|---|
| `remove_agc` | `true` | `true` | Undo the gain that the sonar applied to each range line |
| `apply_tvg` | `true` | `true` | Compensate the transmission loss (spreading and absorption, constant beyond 2.5 m) |
| `gain` | 3000 | 3000 | Constant factor on the result |
| `pixels_per_meter` | 100 | 100 | Resolution of the fan image |
| `max_fan_size_px` | 2000 | 2000 | Cap on the fan width and height, 0: none. The resolution is lowered to respect it |
| `enable_fan_grid` | `true` | `false` | Draw range arcs and bearing lines on the fan image |
| `flip_vertically` | `true` | `true` | Far ranges at the top of the images |
| `fan_jpeg_quality` | 80 | - | Quality of the JPEG images, 1 to 100 (startup only) |
| `rtheta_compressed_format` | `png` | - | `png`: 16 bits, lossless. `jpeg`: 8 bits, about 5 times smaller (startup only) |

| `remove_agc` | `apply_tvg` | Result |
|---|---|---|
| `true` | `true` | Physically corrected reflectivity, for quantitative analysis |
| `true` | `false` | More uniform than the raw data, keeps the loss with range |
| `false` | `false` | Data as sent by the sonar. Lower `gain`: 3000 saturates it |
| `false` | `true` | **Avoid**: the loss is compensated twice and the image saturates |

## `sonar_point_cloud`

File `sonar_point_cloud.yaml`.

| Parameter | Default | YAML | Meaning |
|---|---|---|---|
| `intensity_threshold_16bit` | 32000 | 20480 | Minimum intensity of a point (the viewer publishes 16-bit images) |
| `intensity_threshold` | 125 | 80 | The same, for 8-bit images |
| `pixels_per_meter` | 250 | 100 | Same value as in `sonar_viewer` |
| `flipped_fan_v` | `false` | `false` | `true` when the viewer runs with `flip_vertically: false` |

When the viewer lowers its resolution because of `max_fan_size_px`, the node takes the real scale from the
range of the ping. `use_16bit` is declared but has no effect: the image encoding decides.

## `sonar_saver`

File `sonar_saver.yaml`, read at startup.

| Parameter | YAML | Meaning |
|---|---|---|
| `output_path` | `~/sonar_ws/src/datasets/` | Base directory; `~` is your home directory |
| `dataset_name` | set by the launch file | Name of the sub-folder, by default the name of the bag |

:::{warning}
The node **deletes** an existing `<output_path>/<dataset_name>/sonar/` folder when it starts.
:::

## `sonar_state_estimation`

File `sonar_state_estimation.yaml`. The water density used to convert pressure to depth is that of sea water when
`salinity` is above 0.1 ppt, otherwise fresh water. With `use_accurate_density: true` it is computed from the salinity,
temperature and pressure.
