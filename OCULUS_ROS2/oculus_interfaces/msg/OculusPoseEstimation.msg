# Sonar attitude and depth from its internal sensors. Published by sonar_state_estimation_node on
# `sonar_pose_depth_ahrs`, one per OculusPing2 (oculus_ros2 bag and full launches only).

std_msgs/Header header  # frame_id of the ping; stamp = publication time (now()), not the ping stamp

float64 roll            # Roll from the sonar (degrees)
float64 pitch           # Pitch from the sonar (degrees)
float64 yaw             # Heading from the sonar (degrees)
float64 depth           # Depth from the sonar pressure (m): pressure (bar) * 1e5 / (g * water
                        # density)
