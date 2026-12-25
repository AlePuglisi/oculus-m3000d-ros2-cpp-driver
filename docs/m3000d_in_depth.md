# Oculus M3000d in Depth

More detailed hardware and software information to use, modify or improve the M3000d driver.

## About the M3000d hardware

Main specifications, from the vendor
[user manual](./assets/Oculus_Blueprint_subsea_User_Manual.pdf):

| | Low frequency (`frequency_mode` 1) | High frequency (`frequency_mode` 2) |
|---|---|---|
| Frequency | 1.2 MHz | 3.0 MHz |
| Maximum range | 30 m | 5 m |
| Range resolution | 2.5 mm | 2 mm |
| Horizontal aperture | 130° | 40° |
| Vertical aperture | 20° | 20° |
| Angular resolution | 0.6° | 0.4° |
| Beam separation | 0.25° | 0.10° |

Both modes have a minimum range of 0.1 m, up to 512 beams and up to 40 Hz of update rate. The operating temperature is
-5 to +35 °C.

Use the low frequency for navigation and obstacle detection, the high frequency to inspect close objects.

## Integrated proprioceptive sensors (attitude, heading and pressure)

In addition to the transducers used to generate the acoustic image (transmit sound and record echo),
the sonar integrates additional proprioceptive sensors.

In particular, the M3000d integrates an Attitude and Heading Reference System (AHRS) and a pressure
sensor (sensor models and specifications are not available). The images below show the location and
axis configuration of the AHRS (shared by the Blueprint Subsea technical support team).

```{figure} assets/images/M3000d_AHRS_location.png
:width: 480px
:alt: AHRS location

AHRS location.
```

```{figure} assets/images/M3000d_AHRS_axis.png
:width: 480px
:alt: AHRS axis configuration

AHRS axis configuration.
```

:::{important}
The raw data of the IMU used by the AHRS are not exposed by the SDK.
Roll, pitch and heading are published in degrees on `/sonar/oculus_ping`. From some preliminary tests these data
are not reliable, and calibration is not possible.
:::

The **pressure** is in the same messages, in **bar** (vendor definition), and is also published on `/sonar/pressure`.
Its accuracy has not been measured yet. After removing the static bias and filtering the noise, it should provide
a good measurement of the sonar depth.
