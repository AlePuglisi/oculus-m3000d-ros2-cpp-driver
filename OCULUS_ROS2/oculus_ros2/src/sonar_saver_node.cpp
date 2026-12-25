/**
 *  \file sonar_saver_node.cpp
 *  \brief Implementation of SonarSaver and the \c sonar_saver_node executable.
 *
 *  \author oculus_ros2 contributors: ENSTA Bretagne Robotics (original Oculus ROS 2 driver,
 *          https://github.com/godardma/oculus_ros2) and Alessandro Puglisi (2026)
 *
 *  \copyright BSD 3-Clause License (license of the oculus_ros2 package, see package.xml).
 */

#include <oculus_ros2/sonar_saver_node.hpp>

#include <cstdlib>
#include <stdexcept>

SonarSaver::SonarSaver()
    : Node("sonar_saver")
{
    // Declare parameters
    this->declare_parameter<double>("pixels_per_meter", 100.0);
    this->declare_parameter<std::string>("dataset_name", "year_month_day_hour_minute_second");
    this->declare_parameter<std::string>("output_path", "/path/to/images/dir/");

    // Get parameters
    this->pixels_per_meter_ = this->get_parameter("pixels_per_meter").as_double();
    this->output_path_ = this->get_parameter("output_path").as_string();
    this->dataset_name_ = this->get_parameter("dataset_name").as_string();

    this->create_output_dir_(output_path_, dataset_name_);

    //RCLCPP_INFO(this->get_logger(), "Sonar Saver Parameters:");
    
    // Publishers
    const auto qos = rclcpp::QoS(rclcpp::KeepLast(1)).best_effort();
    //const auto qos = rclcpp::SensorDataQoS().keep_last(1);

    // Set Up Subscribers
    ping_subscriber_ = this->create_subscription<oculus_interfaces::msg::Ping>(
        "ping", qos, std::bind(&SonarSaver::ping_callback_, this, std::placeholders::_1));
    
    cartesian_image_subscriber_ = this->create_subscription<sensor_msgs::msg::Image>(
        "fan_image", qos, std::bind(&SonarSaver::cartesian_image_callback_, this, std::placeholders::_1));

    polar_image_subscriber_ = this->create_subscription<sensor_msgs::msg::Image>(
        "rtheta_image", qos, std::bind(&SonarSaver::polar_image_callback_, this, std::placeholders::_1));

    // Set Up Parameter Callback
    callback_handle_ = this->add_on_set_parameters_callback(
        std::bind(&SonarSaver::parametersCallback, this, std::placeholders::_1));

}

SonarSaver::~SonarSaver()
{
    RCLCPP_INFO(this->get_logger(), "Shutting down Sonar Saver Node");
}

rcl_interfaces::msg::SetParametersResult SonarSaver::parametersCallback(
    const std::vector<rclcpp::Parameter> &parameters)
{
    rcl_interfaces::msg::SetParametersResult result;
    result.successful = true;
    result.reason = "success";
    
    for (const auto &param: parameters)
    {
        if (param.get_name() == "pixels_per_meter") {
            this->pixels_per_meter_ = param.as_double();
            RCLCPP_INFO(this->get_logger(), "Updated pixels_per_meter: %.1f", this->pixels_per_meter_);
        }
    }
    
    return result;
}

void SonarSaver::create_output_dir_(std::string output_path, std::string dataset_name)
{
    // Leading "~" = home directory, so that the configuration works on every machine
    if (output_path == "~" || output_path.rfind("~/", 0) == 0) {
        const char * home = std::getenv("HOME");
        if (home == nullptr) {
            throw std::runtime_error("output_path starts with ~ but HOME is not set");
        }
        output_path.replace(0, 1, home);
    }
    // operator/ adds the separator when output_path has no trailing slash
    this->output_dir_ = (std::filesystem::path(output_path) / dataset_name / "sonar").string() + "/";

    if (std::filesystem::exists(output_dir_))
        std::filesystem::remove_all(output_dir_);

    std::filesystem::create_directories(output_dir_ + "polar/");
    std::filesystem::create_directories(output_dir_ + "cartesian/");

    RCLCPP_INFO(this->get_logger(), "Saving images in %s", output_dir_.c_str());

}

void SonarSaver::ping_callback_(const oculus_interfaces::msg::Ping & sonar_ping_msg)
{
    // Store ping info for potential use in point cloud generation
    this->last_ping_msg_ = sonar_ping_msg;
    this->has_ping_data_ = true;

}

void SonarSaver::cartesian_image_callback_(const sensor_msgs::msg::Image & image_cartesian_msg)
{
    try{
        cv::Mat cartesian_frame = cv_bridge::toCvCopy(image_cartesian_msg, "mono16")->image;

        std::string image_path;
        std::stringstream ss; 
        ss << output_dir_ << "cartesian/" << image_cartesian_msg.header.stamp.sec << "_" << image_cartesian_msg.header.stamp.nanosec << ".png";
        image_path = ss.str();

        cv::imwrite(image_path, cartesian_frame);
    }
    catch(cv_bridge::Exception& e){
        RCLCPP_ERROR(this->get_logger(), "cv_bridge exception: %s", e.what());
    }
}

void SonarSaver::polar_image_callback_(const sensor_msgs::msg::Image & image_polar_msg)
{
    try{
        cv::Mat cartesian_frame = cv_bridge::toCvCopy(image_polar_msg, "mono16")->image;

        std::string image_path;
        std::stringstream ss; 
        ss << output_dir_ << "polar/" << image_polar_msg.header.stamp.sec << "_" << image_polar_msg.header.stamp.nanosec << ".png";
        image_path = ss.str();

        cv::imwrite(image_path, cartesian_frame);
    }
    catch(cv_bridge::Exception& e){
        RCLCPP_ERROR(this->get_logger(), "cv_bridge exception: %s", e.what());
    }
}

/**
 *  \brief Entry point: spin the node until shutdown.
 *  \param[in] argc Argument count (ROS arguments included).
 *  \param[in] argv Argument vector.
 *  \return 0 on a normal shutdown, 1 on a fatal error.
 */
int main(int argc, char * argv[])
{
    rclcpp::init(argc, argv);
    int rc = 0;
    try {
        rclcpp::spin(std::make_shared<SonarSaver>());
    } catch (const std::exception & e) {   // e.g. output_path not writable
        RCLCPP_FATAL(rclcpp::get_logger("sonar_saver"), "Sonar saver terminated: %s", e.what());
        rc = 1;
    }
    rclcpp::shutdown();
    return rc;
}