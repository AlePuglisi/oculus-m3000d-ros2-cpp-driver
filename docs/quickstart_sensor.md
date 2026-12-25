# Quick Start: Sensor Set Up

## 1) Sonar-computer Ethernet connection

Connect the sonar to the computer through an Ethernet connection.

:::{warning}
Never power on the sonar when it is not underwater.
Connect the plug or switch on the power source only when the sonar is in the water.
The electronics are built to work while surrounded by water (cooling system); the sonar heats up very
quickly and can break if this is not respected.
:::

```{figure} assets/images/Sensor_Set_Up.png
:width: 80%
:alt: Oculus sonar connection scheme

Fig. 2: Oculus sonar connection scheme. The computer (6) here runs the ROS2 driver (or the C++ one).
```

## 2) Configure the wired Ethernet connection

On your computer, configure the Ethernet connection in IPv4 with:

- **IPv4 Method**: `Manual`
- **Address**: any free address of the sonar subnet, for example `x1.x2.x3.(x4+1)` where `x1.x2.x3.x4` is the
  sonar IP. The two addresses must be different.
- **Netmask**: `255.255.255.0`

The same from a terminal, until the next reboot (replace the interface name and the address):

```bash
ip -br link                                      # list the interfaces
sudo ip addr add 192.168.1.100/24 dev enp3s0
```

### Find the sonar IP

The sonar broadcasts a status message containing its IP about once per second, on UDP port 52102. It arrives
even when the computer is on another subnet:

```bash
sudo tcpdump -i any -n udp port 52102            # the source address is the sonar
```

You can also read it in [Oculus ViewPoint](https://www.blueprintsubsea.com/oculus/support.php), in the list of
connected devices, and change it there. When the sonar is configured for DHCP and finds no server, it uses an
address starting with `169.254`.

The driver finds the sonar by itself from the same broadcast: there is **no IP address to configure in the driver**.

### Firewall

The status broadcasts must reach the driver. With `ufw` active, allow them:

```bash
sudo ufw allow 52102/udp
```

The data connection (TCP port 52100) is opened by the driver towards the sonar and needs no rule.

## 3) Check the connection

```bash
ping <sonar_ip>
ros2 launch oculus_ros2 oculus_ros2_basic.launch.py
```

The driver prints `Got Oculus status` with the sonar IP, then `Connection successful`. If it stops at
`Connecting with the Oculus Sonar...`, see [Troubleshooting](problems.md#troubleshooting).
