# Status message the sonar broadcasts on UDP port 52102 (OculusStatusMsg in oculus_driver_lib
# Oculus.h). Published on the `status` topic of the sonar node.

OculusHeader hdr                # Standard message header

uint32  device_id               # Device ID
uint16  device_type             # Device type (OculusDeviceType)
uint16  part_number             # Part number (OculusPartNumberType)
uint32  status                  # Status bit field

OculusVersionInfo version_info  # Firmware versions

uint32  ip_addr                 # IP address of the sonar (network byte order)
uint32  ip_mask                 # Network mask of the sonar
uint32  connected_ip_addr       # IP address of the connected client

uint8   mac_addr0               # MAC address byte 0
uint8   mac_addr1               # MAC address byte 1
uint8   mac_addr2               # MAC address byte 2
uint8   mac_addr3               # MAC address byte 3
uint8   mac_addr4               # MAC address byte 4
uint8   mac_addr5               # MAC address byte 5

float64 temperature0            # Internal temperature sensor 0 (deg C)
float64 temperature1            # Internal temperature sensor 1 (deg C)
float64 temperature2            # Internal temperature sensor 2 (deg C)
float64 temperature3            # Internal temperature sensor 3 (deg C)
float64 temperature4            # Internal temperature sensor 4 (deg C)
float64 temperature5            # Internal temperature sensor 5 (deg C)
float64 temperature6            # Internal temperature sensor 6 (deg C)
float64 temperature7            # Internal temperature sensor 7 (deg C)
float64 pressure                # Internal pressure
