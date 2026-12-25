/**
 *  \file sonar_point_cloud_node.hpp
 *  \brief ROS 2 node \c sonar_point_cloud: point cloud from the Cartesian (fan) sonar image.
 *
 *  Auxiliary node (oculus_ros2 launch files only, not part of the payload launch). Subscribes to
 *  \c ping and \c fan_image and publishes \c sonar_point_cloud (sensor_msgs/PointCloud2, frame
 *  \c sonar, xyz only): one point per fan pixel above an intensity threshold, in the sonar plane
 *  (z = 0). The TF world -> sonar is looked up on every image, but not applied yet.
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
#include <sensor_msgs/msg/point_cloud2.hpp>
#include <sensor_msgs/point_cloud2_iterator.hpp>
#include <sensor_msgs/image_encodings.hpp>
#include <oculus_interfaces/msg/ping.hpp>

#include <Eigen/Dense>
#include <Eigen/StdVector>
#include <Eigen/Eigenvalues> 
#include <tf2/LinearMath/Quaternion.h>
#include <tf2/LinearMath/Matrix3x3.h>

#include "tf2_ros/buffer.h"
#include "tf2_ros/transform_listener.h"
#include "tf2_eigen/tf2_eigen.hpp"
#include "geometry_msgs/msg/transform_stamped.hpp"

/**
 *  \class SonarPointCloud
 *  \brief Converts each fan image into a point cloud.
 *
 *  Parameters (all changeable at runtime): \c pixels_per_meter (250, must match the sonar
 *  viewer), \c intensity_threshold (125, MONO8 images), \c intensity_threshold_16bit (32000,
 *  MONO16 images), \c flipped_fan_v (false), \c use_16bit (true; logged only: the bit depth is
 *  taken from the image encoding).
 */
class SonarPointCloud : public rclcpp::Node
{
public:
    /** \brief Read the parameters, create the subscriptions, the publisher and the TF listener. */
    SonarPointCloud();
    /** \brief Log the shutdown. */
    ~SonarPointCloud();

private:
    // Callbacks
    /**
     *  \brief Keep the latest ping.
     *  \param[in] msg Ping message.
     */
    void ping_callback_(const oculus_interfaces::msg::Ping & msg);
    /**
     *  \brief Build and publish the point cloud of one fan image.
     *  \param[in] msg MONO16 or MONO8 fan image from the sonar viewer.
     */
    void cartesian_image_callback_(const sensor_msgs::msg::Image & msg);
    /**
     *  \brief Publish the point cloud of a ping and its fan image (for now: the fan image only).
     *  \param[in] sonar_ping_msg Ping message (not used yet).
     *  \param[in] image_cartesian_msg Fan image.
     */
    void publishPointCloud_(const oculus_interfaces::msg::Ping & sonar_ping_msg, 
                           const sensor_msgs::msg::Image & image_cartesian_msg);

    /** \brief Look up world -> sonar in TF and cache it (a failure is logged and keeps the cache). */
    void updateWorldSonarTransform_();

    /**
     *  \brief Parameter callback: update the members from the new values.
     *  \param[in] parameters Parameters of the set request.
     *  \return Always successful.
     */
    rcl_interfaces::msg::SetParametersResult parametersCallback(
        const std::vector<rclcpp::Parameter> &parameters);

    // Subscribers
    rclcpp::Subscription<oculus_interfaces::msg::Ping>::SharedPtr ping_subscriber_;          ///< \c ping input.
    rclcpp::Subscription<sensor_msgs::msg::Image>::SharedPtr cartesian_image_subscriber_;    ///< \c fan_image input.
    
    // Publishers
    rclcpp::Publisher<sensor_msgs::msg::PointCloud2>::SharedPtr point_cloud_publisher_;      ///< \c sonar_point_cloud output.
    
    // Parameters
    rclcpp::node_interfaces::OnSetParametersCallbackHandle::SharedPtr callback_handle_;  ///< Handle of parametersCallback.
    
    // Configuration
    double pixels_per_meter_;            ///< Fan image resolution [px/m].
    double x_offset_;                    ///< x [m] of the image origin (set from the image size).
    double y_offset_;                    ///< y [m] of the image origin (set from the image size).
    int intensity_threshold_;            ///< Minimum 8-bit intensity of a point.
    bool use_16bit_;                     ///< Parameter \c use_16bit (logged only).
    bool flipped_fan_v_;                 ///< The fan image is flipped vertically.
    double intensity_threshold_16bit_;   ///< Minimum 16-bit intensity of a point.
    
    // State
    oculus_interfaces::msg::Ping last_ping_msg_;  ///< Latest ping.
    bool has_ping_data_ = false;                  ///< True once a ping arrived.

    // tf2 tools
    std::unique_ptr<tf2_ros::Buffer> tf_buffer_;                        ///< TF buffer.
    std::shared_ptr<tf2_ros::TransformListener> tf_listener_{nullptr};  ///< Fills tf_buffer_.

    geometry_msgs::msg::TransformStamped world_sonar_tf_;  ///< Latest world -> sonar transform.
    Eigen::Matrix3d world_sonar_rotation_;                 ///< Its rotation.
    Eigen::Vector3d world_sonar_translation_;              ///< Its translation [m].

};

#endif  // OCULUS_ROS2__SONAR_POINT_CLOUD_NODE_HPP_