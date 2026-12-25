# Oculus network message header (OculusMessageHeader in oculus_driver_lib Oculus.h).

uint16 oculus_id      # Fixed ID 0x4f53 (OCULUS_CHECK_ID)
uint16 src_device_id  # Device ID of the source
uint16 dst_device_id  # Device ID of the destination
uint16 msg_id         # Message identifier (OculusMessageType)
uint16 msg_version    # Message version (2 for the V2 structures)
uint32 payload_size   # Size of the payload, header not included (bytes)
uint16 part_number    # Part number of the sending sonar (OculusPartNumberType)
