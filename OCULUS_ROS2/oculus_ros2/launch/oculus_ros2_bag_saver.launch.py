"""@file oculus_ros2_bag_saver.launch.py
@brief Replay a sonar bag once and save its polar and fan images as PNG files.

    ros2 launch oculus_ros2 oculus_ros2_bag_saver.launch.py bag_path:=/abs/path/to/bag \\
        [output_path:=/abs/output/dir]

Plays `bag_path` once and starts the viewer and `sonar_saver` (cfg/sonar_saver.yaml). The saver's
`dataset_name` is the last component of `bag_path`, so the images go to
`<output_path>/<bag name>/sonar/{polar,cartesian}/`. `output_path` defaults to the value of
cfg/sonar_saver.yaml. The bag must hold `/sonar/ping`.

Unless FASTRTPS_DEFAULT_PROFILES_FILE is already set, the nodes use cfg/fastdds_large_images.xml:
with the default middleware settings most fan images above ~0.5 MB are lost.

@warning The saver deletes that `sonar/` folder at startup if it already exists.

@author oculus_ros2 contributors: ENSTA Bretagne Robotics (original Oculus ROS 2 driver,
        https://github.com/godardma/oculus_ros2) and Alessandro Puglisi (2026)

@copyright BSD 3-Clause License (license of the oculus_ros2 package, see package.xml).
"""

import os

import yaml

from ament_index_python.packages import get_package_share_directory
from launch import LaunchDescription
from launch_ros.actions import Node
from launch.substitutions import LaunchConfiguration, PythonExpression
from launch.actions import DeclareLaunchArgument, ExecuteProcess, SetEnvironmentVariable

def generate_launch_description():
    """@brief Build the launch description.

    @return Bag playback with the sonar viewer and the image saver (LaunchDescription).
    """

    viewer_config = os.path.join(
        get_package_share_directory("oculus_ros2"), "cfg", "sonar_viewer.yaml"
    )
    saver_config = os.path.join(
        get_package_share_directory("oculus_ros2"), "cfg", "sonar_saver.yaml"
    )

    bag_path_arg = DeclareLaunchArgument(
        'bag_path',
        default_value='/home/user/rosbag2',
        description='Absolute ROS2 bag path'
    )
    bag_path = LaunchConfiguration('bag_path')

    # output_path of the YAML, unless given on the command line
    with open(saver_config) as f:
        yaml_output_path = yaml.safe_load(f)["/**"]["ros__parameters"]["output_path"]
    output_path_arg = DeclareLaunchArgument(
        'output_path',
        default_value=yaml_output_path,
        description='Directory of the saved images ("~" = home directory)'
    )

    # Fan images are large: see the header of the profile
    dds_profile = os.environ.get("FASTRTPS_DEFAULT_PROFILES_FILE") or os.path.join(
        get_package_share_directory("oculus_ros2"), "cfg", "fastdds_large_images.xml"
    )

    # Last component of bag_path, tolerant of a trailing slash
    # bag_name = PythonExpression([
    #     "__import__('os').path.basename(__import__('os').path.normpath('",
    #     bag_path,
    #     "'))"
    # ])
    bag_name = PythonExpression(["'", bag_path, "'.rstrip('/').split('/')[-1]"])

    sonar_viewer_node = Node(
        package="oculus_ros2",
        executable="sonar_viewer_node",
        name="sonar_viewer",
        parameters=[viewer_config],
        namespace="sonar",
        output="screen",
    )

    sonar_saver_node = Node(
        package="oculus_ros2",
        executable="sonar_saver_node",
        name="sonar_saver",
        parameters=[
            saver_config,
            {"dataset_name": bag_name, "output_path": LaunchConfiguration('output_path')},
        ],
        namespace="sonar",
        output="screen",
    )

    # Add the bag playback process
    bag_play_process = ExecuteProcess(
        cmd=['ros2', 'bag', 'play', bag_path],
        output='screen'
    )

    return LaunchDescription([

        bag_path_arg,
        output_path_arg,
        SetEnvironmentVariable("FASTRTPS_DEFAULT_PROFILES_FILE", dds_profile),

        bag_play_process,
        sonar_viewer_node,
        sonar_saver_node
    ])
