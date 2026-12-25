# Firmware versions of the sonar, from its status message (OculusVersionInfo in
# oculus_driver_lib Oculus.h).

uint32 firmware_version0  # ARM0 firmware version: major (8 bits), minor (8 bits), build (16 bits)
uint32 firmware_date0     # ARM0 firmware date
uint32 firmware_version1  # ARM1 firmware version: major (8 bits), minor (8 bits), build (16 bits)
uint32 firmware_date1     # ARM1 firmware date
uint32 firmware_version2  # FPGA bitfile version
uint32 firmware_date2     # FPGA bitfile date
