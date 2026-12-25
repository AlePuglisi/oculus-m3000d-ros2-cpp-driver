/**
 *  \file sonar_saver_node.hpp
 *  \brief ROS 2 node \c sonar_saver: saves the polar and fan sonar images as 16-bit PNG files.
 *
 *  Auxiliary node (oculus_ros2 launch files only, not part of the payload launch). Subscribes to
 *  \c ping, \c fan_image and \c rtheta_image; writes
 *  <tt>\<output_path\>/\<dataset_name\>/sonar/{polar,cartesian}/\<sec\>_\<nanosec\>.png</tt>.
 *
 *  \warning At startup the node deletes an existing <tt>\<output_path\>/\<dataset_name\>/sonar/</tt>
 *           folder with its content.
 *
 *  \author oculus_ros2 contributors: ENSTA Bretagne Robotics (original Oculus ROS 2 driver,
 *          https://github.com/godardma/oculus_ros2) and Alessandro Puglisi (2026)
 *
 *  \copyright BSD 3-Clause License (license of the oculus_ros2 package, see package.xml).
 */

#ifndef OCULUS_ROS2__SONAR_POINT_CLOUD_NODE_HPP_
#define OCULUS_ROS2__SONAR_POINT_CLOUD_NODE_HPP_

#include <rclcpp/rclcpp.hpp>
#include <sensor_msgs/msg/image.hpp>
#include <sensor_msgs/image_encodings.hpp>
#include <oculus_interfaces/msg/ping.hpp>

#include <opencv2/opencv.hpp>
#include <opencv2/core.hpp>
#include <opencv2/highgui/highgui.hpp>
#include <opencv2/imgproc/imgproc.hpp>

#include <cv_bridge/cv_bridge.hpp>

#include "rcl_interfaces/msg/set_parameters_result.hpp"

#include <sstream>
#include <iomanip>
#include <filesystem>

/**
 *  \class SonarSaver
 *  \brief Writes every received sonar image to disk, named after its header stamp.
 *
 *  Parameters: \c output_path (directory, a leading "~" is the home directory), \c dataset_name (sub-folder),
 *  \c pixels_per_meter (100, informational).
 */
class SonarSaver : public rclcpp::Node
{
public:
    /** \brief Read the parameters, (re)create the output folders and subscribe. */
    SonarSaver();
    /** \brief Log the shutdown. */
    ~SonarSaver();

private:
    // Callbacks
    /**
     *  \brief Keep the latest ping.
     *  \param[in] msg Ping message.
     */
    void ping_callback_(const oculus_interfaces::msg::Ping & msg);
    /**
     *  \brief Save a fan image in \c cartesian/ (converted to 16 bits).
     *  \param[in] msg Fan image.
     */
    void cartesian_image_callback_(const sensor_msgs::msg::Image & msg);
    /**
     *  \brief Save a polar image in \c polar/ (converted to 16 bits).
     *  \param[in] msg Polar image.
     */
    void polar_image_callback_(const sensor_msgs::msg::Image & msg);
    // Utils
    /**
     *  \brief Delete and recreate <tt>\<output_dir\>/\<dataset_name\>/sonar/</tt> with its
     *         \c polar/ and \c cartesian/ sub-folders.
     *  \param[in] output_dir Base directory; a leading "~" is the home directory.
     *  \param[in] dataset_name Dataset sub-folder.
     */
    void create_output_dir_(std::string output_dir, std::string dataset_name);

    /**
     *  \brief Parameter callback: only \c pixels_per_meter is applied at runtime.
     *  \param[in] parameters Parameters of the set request.
     *  \return Always successful.
     */
    rcl_interfaces::msg::SetParametersResult parametersCallback(
        const std::vector<rclcpp::Parameter> &parameters);

    // Subscribers
    rclcpp::Subscription<oculus_interfaces::msg::Ping>::SharedPtr ping_subscriber_;        ///< \c ping input.
    rclcpp::Subscription<sensor_msgs::msg::Image>::SharedPtr cartesian_image_subscriber_;  ///< \c fan_image input.
    rclcpp::Subscription<sensor_msgs::msg::Image>::SharedPtr polar_image_subscriber_;      ///< \c rtheta_image input.
    
    // Parameters
    rclcpp::node_interfaces::OnSetParametersCallbackHandle::SharedPtr callback_handle_;  ///< Handle of parametersCallback.

    // Configuration
    double pixels_per_meter_;   ///< Fan image resolution [px/m] (informational).
    std::string dataset_name_;  ///< Dataset sub-folder.
    std::string output_path_;   ///< Base directory.
    std::string output_dir_;    ///< Resolved <tt>\<output_path\>/\<dataset_name\>/sonar/</tt>.

    // State
    oculus_interfaces::msg::Ping last_ping_msg_;  ///< Latest ping.
    bool has_ping_data_ = false;                  ///< True once a ping arrived.
    

};

#endif  // OCULUS_ROS2__SAVER_NODE_HPP_