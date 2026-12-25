/**
 *  \file sonar_state_estimation_node.hpp
 *  \brief ROS 2 node \c sonar_state_estimation: sonar attitude and depth from its own sensors.
 *
 *  Auxiliary node (oculus_ros2 launch files only, not part of the payload launch). From each
 *  \c oculus_ping it publishes \c sonar_pose_depth_ahrs (oculus_interfaces/OculusPoseEstimation:
 *  roll, pitch, yaw and depth from the sonar pressure) and broadcasts the TF world -> sonar.
 *
 *  \author oculus_ros2 contributors: ENSTA Bretagne Robotics (original Oculus ROS 2 driver,
 *          https://github.com/godardma/oculus_ros2) and Alessandro Puglisi (2026)
 *
 *  \copyright BSD 3-Clause License (license of the oculus_ros2 package, see package.xml).
 */

#ifndef OCULUS_ROS2__SONAR_STATE_ESTIMATION_NODE_HPP_
#define OCULUS_ROS2__SONAR_STATE_ESTIMATION_NODE_HPP_

#include <rclcpp/rclcpp.hpp>
#include <oculus_interfaces/msg/ping.hpp>
#include <oculus_interfaces/msg/oculus_ping2.hpp>
#include <oculus_interfaces/msg/oculus_pose_estimation.hpp>

#include <Eigen/Dense>
#include <Eigen/StdVector>
#include <Eigen/Eigenvalues> 
#include <tf2/LinearMath/Quaternion.h>
#include <tf2/LinearMath/Matrix3x3.h>

#include "tf2_ros/buffer.h"
#include "tf2_ros/transform_broadcaster.h"
#include "tf2_eigen/tf2_eigen.hpp"
#include "geometry_msgs/msg/transform_stamped.hpp"


#include <cmath>


/** \brief Physical constants and water density. */
namespace phy 
{
    const double GRAVITY       = 9.80665;   ///< [m/s^2]
    const double SEA_DENSITY   = 1023.6;    ///< [kg/m^3]
    const double FRESH_DENSITY = 997.0474;   ///< [kg/m^3]

    /**
     *  \brief Calculate seawater density using the UNESCO EOS-80 equation of state.
     *
     *  \param[in] S Salinity (PSU or g/kg), typical range 0-42.
     *  \param[in] T Temperature [deg C], typical range -2 to 40.
     *  \param[in] P Pressure [bar], as in the EOS-80 secant bulk modulus (the caller passes the
     *             sonar pressure, which the Oculus SDK gives in bar).
     *  \return Density [kg/m^3].
     */
    double seawater_density(double S, double T, double P); 

}


/**
 *  \class SonarStateEstimation
 *  \brief Publishes the sonar attitude (from its AHRS) and depth (from its pressure sensor).
 *
 *  Depth = pressure / (g * density), with the sonar pressure converted from bar to Pa. The density
 *  is FRESH_DENSITY, SEA_DENSITY when \c salinity > 0.1, or EOS-80 (phy::seawater_density) with
 *  \c use_accurate_density. The pose message is stamped with the reception time (now()), not
 *  with the ping stamp.
 *
 *  Parameters: \c salinity (0), \c use_accurate_density (false), both changeable at runtime.
 */
class SonarStateEstimation : public rclcpp::Node
{
public:
    /** \brief Read the parameters, create the subscription, the publisher and the TF broadcaster. */
    SonarStateEstimation();
    /** \brief Log the shutdown. */
    ~SonarStateEstimation();

private:
    // Callbacks
    /**
     *  \brief Compute and publish the pose of one ping, then broadcast its TF.
     *  \param[in] oculus_ping_msg Ping with attitude, temperature and pressure.
     */
    void oculusPingCallback_(const oculus_interfaces::msg::OculusPing2 & oculus_ping_msg);

    /**
     *  \brief Broadcast world -> sonar: rotation from roll, pitch, yaw; translation (0, 0, depth).
     *  \param[in] oculus_pose_msg Pose estimate.
     */
    void updateWorldSonarTransform_(const oculus_interfaces::msg::OculusPoseEstimation & oculus_pose_msg);

    /**
     *  \brief Parameter callback: update \c salinity and \c use_accurate_density.
     *  \param[in] parameters Parameters of the set request.
     *  \return Always successful.
     */
    rcl_interfaces::msg::SetParametersResult parametersCallback(
        const std::vector<rclcpp::Parameter> &parameters);

    // Subscribers
    rclcpp::Subscription<oculus_interfaces::msg::OculusPing2>::SharedPtr oculus_ping_subscriber_;  ///< \c oculus_ping input.
    
    // Publishers
    rclcpp::Publisher<oculus_interfaces::msg::OculusPoseEstimation>::SharedPtr oculus_pose_publisher_;  ///< \c sonar_pose_depth_ahrs output.
    
    // Parameters
    rclcpp::node_interfaces::OnSetParametersCallbackHandle::SharedPtr callback_handle_;  ///< Handle of parametersCallback.
    
    // Configuration
    double roll_;      ///< Not used.
    double pitch_;     ///< Not used.
    double heading_;   ///< Not used.
    double depth_;     ///< Not used.

    double salinity_;               ///< Salinity [PSU].
    double water_density_;          ///< Not used.
    bool use_accurate_density_;     ///< Use EOS-80 for the density.

    // tf tools 
    geometry_msgs::msg::TransformStamped world_sonar_tf_;  ///< Latest world -> sonar transform.
    Eigen::Matrix3d world_sonar_rotation_;                 ///< Not used.
    Eigen::Vector3d world_sonar_translation_;              ///< Not used.

    std::shared_ptr<tf2_ros::TransformBroadcaster> sonar_tf_broadcaster_{nullptr};  ///< /tf publisher.

};

#endif  // OCULUS_ROS2__SONAR_STATE_ESTIMATION_NODE_HPP_