"""@file oculus_ros2.launch.py
@brief Standalone sonar launch: driver, viewer and RViz.

    ros2 launch oculus_ros2 oculus_ros2.launch.py

Starts `/sonar/oculus_sonar` (cfg/oculus_sonar.yaml), `/sonar/sonar_viewer`
(cfg/sonar_viewer.yaml) and RViz with cfg/sonar_camera.rviz. These are the package's own configs;
the payload launch (multi_sensors_utils) uses the copies in multi_sensors_utils/cfg/.

@author oculus_ros2 contributors: ENSTA Bretagne Robotics (original Oculus ROS 2 driver,
        https://github.com/godardma/oculus_ros2) and Alessandro Puglisi (2026)

@copyright BSD 3-Clause License (license of the oculus_ros2 package, see package.xml).
"""

import os

from ament_index_python.packages import get_package_share_directory
from launch import LaunchDescription
from launch_ros.actions import Node
from launch.substitutions import Command


def generate_launch_description():
    """@brief Build the launch description.

    @return Live sonar, viewer and RViz (LaunchDescription).
    """

    sonar_config = os.path.join(
        get_package_share_directory("oculus_ros2"), "cfg", "oculus_sonar.yaml"
    )
    viewer_config = os.path.join(
        get_package_share_directory("oculus_ros2"), "cfg", "sonar_viewer.yaml"
    )

    oculus_sonar_node = Node(
        package="oculus_ros2",
        executable="oculus_sonar_node",
        name="oculus_sonar",
        parameters=[sonar_config],
        namespace="sonar",
        remappings=[
            ("status", "status"),
            ("ping", "ping"),
            ("temperature", "temperature"),
            ("pressure", "pressure"),
        ],
        output="screen",
    )

    sonar_viewer_node = Node(
        package="oculus_ros2",
        executable="sonar_viewer_node",
        name="sonar_viewer",
        parameters=[viewer_config],
        namespace="sonar",
        output="screen",
    )

    rviz_node =  Node(
            package='rviz2',
            namespace='',
            executable='rviz2',
            name='rviz2',
            arguments=['-d' + os.path.join(get_package_share_directory('oculus_ros2'), 'cfg', 'sonar_camera.rviz')]
        )
    


    return LaunchDescription([
        oculus_sonar_node,
        sonar_viewer_node,
        rviz_node
    ])