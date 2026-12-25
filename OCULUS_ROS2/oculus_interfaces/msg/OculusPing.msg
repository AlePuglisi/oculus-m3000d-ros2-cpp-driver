# V1 ping result header (OculusSimplePingResult in oculus_driver_lib Oculus.h).
# Not published by oculus_ros2: the driver publishes Ping (`ping`) and OculusPing2 (`oculus_ping`).

std_msgs/Header header         # Stamp and frame_id (not set by the oculus_ros2 converter)

OculusFireConfig fire_message  # Configuration used for this ping
uint32  ping_id                # Incrementing ping number
uint32  status                 # Ping status
float64 frequency              # Acoustic frequency (Hz)
float64 temperature            # External temperature (deg C)
float64 pressure               # External pressure (bar)
float64 speed_of_sound_used    # Speed of sound actually used (m/s)
uint32  ping_start_time        # Ping start time (sonar clock)
uint8   data_size              # Size of one image sample: 0 = 1 byte, 1 = 2, 2 = 3, 3 = 4
                               # (DataSizeType)
float64 range_resolution       # Range of one range line (m)
uint16  n_ranges               # Number of range lines in the image
uint16  n_beams                # Number of beams (bearings) in the image
uint32  image_offset           # Offset of the image data from the start of the message (bytes)
uint32  image_size             # Size of the image data (bytes)
uint32  message_size           # Total size of the network message (bytes)

uint8[] data                   # Message data (not set by the oculus_ros2 converter)
