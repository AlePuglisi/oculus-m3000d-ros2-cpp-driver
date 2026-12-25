# V2 ping configuration (fire message) echoed in each V2 ping result (OculusSimpleFireMessage2 in
# oculus_driver_lib Oculus.h). Published inside OculusPing2 on `oculus_ping`. ping_rate and
# network_speed are not echoed reliably by the sonar.

OculusHeader head                # Standard message header
uint8   master_mode              # 1 = low frequency (1.2 MHz, wide), 2 = high frequency (3.0 MHz,
                                 # narrow)
uint8   ping_rate                # Maximum ping rate: 0 = 10 Hz, 1 = 15 Hz, 2 = 40 Hz, 3 = 5 Hz, 4 =
                                 # 2 Hz, 5 = standby
uint8   network_speed            # Maximum sonar output (Mbit/s); 0 or 255 = link speed
uint8   gamma_correction         # Gamma: 0 and 255 = 1.0, 127 = 0.5
uint8   flags                    # Bit field: bit 0 range in m (else %), bit 1 16-bit image (else
                                 # 8-bit), bit 2 send gains, bit 3 simple ping result (else full),
                                 # bit 6 512 beams (else 256)
float64 range                    # Range demand, in m or % depending on flags bit 0
float64 gain_percent             # Gain applied by the sonar (%): the request at 1.2 MHz,
                                 # 40 + 0.6 x request at 3 MHz
float64 speed_of_sound           # Speed of sound (m/s); 0 = computed by the sonar from the salinity
float64 salinity                 # Salinity (ppt); 0 in fresh water
uint32 ext_flags                 # Extended flags (params::extFlagsWord in oculus_sonar_node.hpp)
uint32[2] reserved0              # Reserved
uint32 beacon_locator_frequency  # Beacon locator frequency
uint32[5] reserved1              # Reserved
