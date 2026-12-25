#! /usr/bin/python3

# BSD 3-Clause License
#
# Copyright (c) 2022, ENSTA-Bretagne
# All rights reserved.
#
# Redistribution and use in source and binary forms, with or without
# modification, are permitted provided that the following conditions are met:
#
# 1. Redistributions of source code must retain the above copyright notice, this
#    list of conditions and the following disclaimer.
#
# 2. Redistributions in binary form must reproduce the above copyright notice,
#    this list of conditions and the following disclaimer in the documentation
#    and/or other materials provided with the distribution.
#
# 3. Neither the name of the copyright holder nor the names of its
#    contributors may be used to endorse or promote products derived from
#    this software without specific prior written permission.
#
# THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
# AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
# IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
# DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE
# FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
# DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
# SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
# CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
# OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
# OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

"""@file oculus_to_rosbag.py
@brief Converts a .oculus recording (Oculus ViewPoint file) into a ROS 2 bag of Ping messages.

    python3 oculus_to_rosbag.py <file.oculus> <destination_dir> [--secondsoffset S] [--topicname T]

Each ping becomes an oculus_interfaces/Ping on `--topicname` (default `/sonar/oculus`), stamped
with its file time plus `--secondsoffset`. The bag (sqlite3) is written to
`<destination_dir>/<file name without .oculus>`. `--startingtime` and `--endingtime` are parsed but
not used.

@author ENSTA Bretagne Robotics (original Oculus ROS 2 driver, https://github.com/godardma/oculus_ros2);
        kept in the Barreleye payload by Alessandro Puglisi (2026)

@copyright BSD 3-Clause License, Copyright (c) 2022, ENSTA-Bretagne (full notice above).
"""

from rclpy.time import Time
from rclpy.impl.implementation_singleton import rclpy_implementation as _rclpy
import rosbag2_py
from oculus_interfaces.msg import Ping
from rclpy.serialization import serialize_message
from rclpy.clock import Clock
import time


import matplotlib.pyplot as plt
import argparse
from oculus_python.files import OculusFileReader


class RosBagCreator:
    """@brief Small wrapper around rosbag2_py.SequentialWriter (sqlite3 storage)."""

    def __init__(self, output_pass="bag_test"):
        """@brief Open a new bag for writing.

        @param output_pass Path of the output bag (default `bag_test`).
        """

        ## Bag writer.
        self.writer = rosbag2_py.SequentialWriter()

        storage_options = rosbag2_py._storage.StorageOptions(
            uri=output_pass, storage_id="sqlite3"
        )
        converter_options = rosbag2_py._storage.ConverterOptions("", "")
        self.writer.open(storage_options, converter_options)

    def new_topic(self, name, type, serialization_format="cdr"):
        """@brief Declare a topic in the bag.

        @param name Topic name.
        @param type ROS message type, e.g. `oculus_interfaces/msg/Ping`.
        @param serialization_format Serialization format (default `cdr`).
        """
        topic_info = rosbag2_py._storage.TopicMetadata(
            name=name, type=type, serialization_format=serialization_format
        )
        self.writer.create_topic(topic_info)

    def custom_clock(self, nanoseconds=None):
        """@brief Build an rclpy Time from a time in nanoseconds, or the current time.

        @param nanoseconds Time [ns]; None gives Clock().now().
        @return rclpy.time.Time at `nanoseconds`.
        """
        if nanoseconds == None:
            return Clock().now()
        ClockType = _rclpy.ClockType
        clock_type = ClockType.SYSTEM_TIME
        __clock = _rclpy.Clock(clock_type)
        with Clock().handle:
            rcl_time = __clock.get_now()
        return Time(nanoseconds=nanoseconds, clock_type=Clock().clock_type)

    def publish(self, topic_name, msg, nanoseconds=None):
        """@brief Write one message to the bag.

        @param topic_name Topic name (declared with new_topic()).
        @param msg ROS message to write.
        @param nanoseconds Bag time of the message [ns]; None uses the current time.
        """
        self.writer.write(
            topic_name,
            serialize_message(msg),
            self.custom_clock(nanoseconds).nanoseconds,
        )


class Oculus_parser(RosBagCreator):
    """@brief Parses the command line, opens the bag and converts the .oculus file."""

    def __init__(self):
        """@brief Parse the command line, open the output bag and declare the Ping topic."""
        parser = argparse.ArgumentParser(
            prog="oculus_to_bag", description=".oculus file parser to rosbag."
        )
        parser.add_argument(
            "filename", type=str, help="Path to a .oculus file to display"
        )
        parser.add_argument(
            "destination", type=str, help="Path to the folder to save the rosbag."
        )
        parser.add_argument(
            "--secondsoffset",
            type=float,
            default=0,
            help="Set a time offset in seconds. Useful to handle time lignes to utc. A secondsoffset of 1 will write the rosbag 1s later that written in the .oculus file. Default to 0",
        )
        # TODO(hugoyvrn)
        parser.add_argument(
            "-st",
            "--startingtime",
            type=float,
            default=0,
            help="Nombre of seconds since the Epoch for the rosbag startingtime. No data timestamped before startingtime will be taken into account. Default to None.",
        )
        # TODO(hugoyvrn)
        parser.add_argument(
            "-et",
            "--endingtime",
            type=float,
            default=0,
            help="Nombre of seconds since the Epoch for the rosbag endingtime. No data timestamped after endingtime will be taken into account. Default to None.",
        )
        parser.add_argument(
            "--topicname",
            type=str,
            default="/sonar/oculus",
            help="Set the topic name for oculus message. Default to '/sonar/oculus'",
        )
        ## Parsed command line.
        self.args = parser.parse_args()
        ## Output bag path.
        self.output_pass = (
            self.args.destination + "/" + self.args.filename.split("/")[-1][:-7]
        )
        self.output_pass.replace("//", "/")
        self.output_pass.replace("/./", "/")
        super().__init__(self.output_pass)

        print("[oculus_to_bag] Opening", self.args.filename)

        self.new_topic(name=self.args.topicname, type="oculus_interfaces/msg/Ping")

    def create_ros_oculus_msg(self, ping_msg):
        """@brief Convert a ping read from the file into an oculus_interfaces/Ping message.

        @param ping_msg Ping from OculusFileReader.
        @return The Ping message, stamped with the file time plus `--secondsoffset`.
        """
        ros_msg = Ping()

        seconds = ping_msg.timestamp_micros() * 1e-6 + self.args.secondsoffset
        ros_msg.header.stamp.sec = int(seconds)
        ros_msg.header.stamp.nanosec = int((seconds % 1) * 1e9)

        ros_msg.header.frame_id = "sonar"

        ros_msg.range = ping_msg.range()
        ros_msg.gain_percent = ping_msg.gain_percent()
        ros_msg.frequency = ping_msg.frequency()
        ros_msg.speed_of_sound_used = ping_msg.speed_of_sound_used()
        ros_msg.range_resolution = ping_msg.range_resolution()
        ros_msg.temperature = ping_msg.temperature()
        ros_msg.pressure = ping_msg.pressure()
        ros_msg.master_mode = ping_msg.master_mode()
        ros_msg.has_gains = ping_msg.has_gains()
        ros_msg.n_ranges = ping_msg.range_count()
        ros_msg.n_beams = ping_msg.bearing_count()
        ros_msg.step = (
            ping_msg.bearing_count() * ping_msg.sample_size() + 4 * ping_msg.has_gains()
        )
        ros_msg.sample_size = ping_msg.sample_size()
        ros_msg.bearings = ping_msg.bearing_data()
        ros_msg.ping_data = ping_msg.message().data().tolist()

        # print(">>>>>>>>>>><", ros_msg, "\n\n")

        return ros_msg

    def parse(self):
        """@brief Read every ping of the file and write it to the bag."""

        print(
            "[oculus_to_bag] Parsing {} to {}. This may take few seconds.".format(
                self.args.filename, self.output_pass
            )
        )

        ## Reader of the .oculus file.
        self.file = OculusFileReader(self.args.filename)
        # this can be called several time to iterate through the pings
        ping_msg = self.file.read_next_ping()
        # will return None when finished
        if ping_msg is None:
            print("[oculus_to_bag] File seems to be empty. Aborting.")
            return

        k = 0
        start_time = time.perf_counter()

        while ping_msg:
            k += 1
            # print(k)
            elapsed_time = time.perf_counter() - start_time
            print(
                "[oculus_to_bag] {} pings have been parsed in {:.2f} seconds.".format(
                    k, elapsed_time
                ),
                end="\r",
            )

            ros_msg = self.create_ros_oculus_msg(ping_msg)

            self.publish(
                topic_name=self.args.topicname,
                msg=ros_msg,
                nanoseconds=ping_msg.timestamp_micros() * 1e3
                + self.args.secondsoffset * 1e9,
            )

            # this can be called several time to iterate through the pings
            ping_msg = self.file.read_next_ping()
            # will return None when finished

        print("\n")
        print("[oculus_to_bag] File parsing is done")


if __name__ == "__main__":
    ## Converter instance.
    parseur = Oculus_parser()
    parseur.parse()