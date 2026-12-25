/**
 *  \file sonar_viewer_node.hpp
 *  \brief ROS 2 node \c sonar_viewer: turns sonar pings into polar and Cartesian (fan) images.
 *
 *  Subscribes to \c ping and publishes, relative to the namespace (best effort, depth 1):
 *  - \c rtheta_image (MONO16): polar image, ranges x beams;
 *  - \c compressed_rtheta_image: the polar image as 16-bit PNG (lossless) or 8-bit JPEG
 *    (\c rtheta_compressed_format);
 *  - \c fan_image (MONO16): Cartesian image of the fan;
 *  - \c compressed_fan_image: the fan as 8-bit JPEG, for remote display.
 *
 *  Nothing is computed while no topic has a subscriber. The echo processing can remove the
 *  sonar's adaptive gain (AGC), apply a time-variable gain (TVG) and a fixed gain. Runs as
 *  \c /sonar/sonar_viewer, on the Pi with <tt>sonar_viewer:=true</tt> so that only the JPEG images
 *  cross the link.
 *
 *  \author oculus_ros2 contributors: ENSTA Bretagne Robotics (original Oculus ROS 2 driver,
 *          https://github.com/godardma/oculus_ros2) and Alessandro Puglisi (2026)
 *
 *  \copyright BSD 3-Clause License (license of the oculus_ros2 package, see package.xml).
 */

#ifndef OCULUS_ROS2__SONAR_VIEWER_NODE_HPP_
#define OCULUS_ROS2__SONAR_VIEWER_NODE_HPP_

#include <queue>
#include <condition_variable>
#include <cstdint>
#include <vector>

#include "rclcpp/rclcpp.hpp"
#include "sensor_msgs/msg/image.hpp"
#include "sensor_msgs/msg/compressed_image.hpp"
#include <oculus_interfaces/msg/ping.hpp>

#include <cv_bridge/cv_bridge.hpp>

#include <opencv2/core.hpp>
#include <opencv2/highgui/highgui.hpp>
#include <opencv2/imgproc/imgproc.hpp>

#include "rcl_interfaces/msg/set_parameters_result.hpp"

/**
 *  \class SonarViewer
 *  \brief Sonar image node: polar and fan images, raw and compressed.
 *
 *  Input pings may carry 8-bit or 16-bit samples (\c bit_depth of the sonar node, readable in
 *  each ping's \c sample_size). 8-bit samples are multiplied by 256 to the 16-bit range, so
 *  \c gain keeps its scale and every output stays MONO16 (or 8-bit JPEG) whatever the input.
 *
 *  Parameters (changeable at runtime unless noted):
 *  - \c remove_agc (true): undo the sonar's per-row gain, using the gains sent with each ping;
 *  - \c apply_tvg (true): compensate the transmission loss (see TL_M3000d_()), clamped beyond 2.5 m;
 *  - \c gain (3000): gain applied to the echo (overrides the sonar gain);
 *  - \c pixels_per_meter (100): fan resolution; \c max_fan_size_px (2000, 0 = no cap) lowers it
 *    per ping when the fan would be larger;
 *  - \c enable_fan_grid (true), \c flip_vertically (true): fan appearance;
 *  - \c fan_jpeg_quality (80, startup only), \c rtheta_compressed_format (\c png or \c jpeg,
 *    startup only).
 */
class SonarViewer : public rclcpp::Node {
public:
    /**
     *  \brief Declare the parameters and create the subscription and the four publishers.
     *  \throws std::invalid_argument on an out-of-range parameter.
     */
    SonarViewer();
    /** \brief Log the shutdown. */
    ~SonarViewer();

private:

    // Possible Multithread implementation for the echo processing
    // std::queue<oculus_interfaces::msg::Ping> ping_queue_;
    // std::mutex queue_mutex_;
    // std::condition_variable queue_cv_;
    // std::thread processing_thread_;
    // std::atomic<bool> quit_{false};
    // void processing_loop();
    
    bool remove_agc_;           ///< Flag for Adaptive Gain Control (AGC) removal
    bool apply_tvg_;            ///< Flag for Time Variable Gain (TVG) application 
    double gain_applied_;       ///< Gain applied on sonar echo (ovveride sonar gain)
    double pixels_per_meter_;   ///< pixels/meter used in Fan (cartesian) image resolution
    bool enable_fan_grid_;      ///< Flag for Fan grid application (TODO: apply on an opencv image rather than ROS)
    bool flip_vertically_;      ///< Flag for Flipping sonar image vertically
    int64_t max_fan_size_px_;   ///< Cap on the fan image width/height (0 = no cap): pixels_per_meter is reduced per ping
    std::vector<uint16_t> polar_;  ///< Processed polar image (n_ranges x n_beams), reused across pings
    std::size_t last_sample_size_{0};  ///< Bytes per sample of the last ping (logged on change)

    rclcpp::Subscription<oculus_interfaces::msg::Ping>::SharedPtr ping_subscriber_;               ///< ROS Subsciber to Oculus Ping
    rclcpp::Publisher<sensor_msgs::msg::Image>::SharedPtr rtheta_publisher_;                      ///< ROS Publihser of Polar Image
    rclcpp::Publisher<sensor_msgs::msg::CompressedImage>::SharedPtr rtheta_compressed_publisher_; ///< ROS Publihser to Compressed Polar Image
    rclcpp::Publisher<sensor_msgs::msg::Image>::SharedPtr xy_publisher_;                          ///< ROS Publihser to Cartesian Image
    rclcpp::Publisher<sensor_msgs::msg::CompressedImage>::SharedPtr xy_compressed_publisher_;     ///< Cartesian image, 8-bit JPEG (display)
    int fan_jpeg_quality_;      ///< JPEG quality of compressed_fan_image and of a JPEG compressed_rtheta_image
    bool rtheta_jpeg_;          ///< compressed_rtheta_image as 8-bit JPEG (display) instead of 16-bit PNG

    OnSetParametersCallbackHandle::SharedPtr callback_handle_;  ///< ROS callback handler for paramter update
    
    /**
     *  \brief Parameter callback: validate, then apply the new values to the members.
     *  \param[in] parameters Parameters of the set request.
     *  \return successful = false when pixels_per_meter <= 0 or max_fan_size_px < 0.
     */
    rcl_interfaces::msg::SetParametersResult parametersCallback_(
        const std::vector<rclcpp::Parameter> &parameters); 
    /**
     *  \brief Ping callback: build the processed polar image and publish the requested images.
     *
     *  The image layout comes from the message fields (SON-08); a ping with an unsupported layout
     *  is dropped with a throttled warning. Returns at once when no output has a subscriber.
     *
     *  \param[in] ping_msg Ping from the sonar driver.
     */
    void pingCallback_(const oculus_interfaces::msg::Ping & ping_msg); 
    /**
     *  \brief Polar to Cartesian conversion of one ping, then publish \c fan_image and/or
     *         \c compressed_fan_image.
     *  \param[in] ping_msg Ping (range, bearings, header).
     *  \param[in] polar Processed polar image, n_ranges x n_beams, row-major.
     */
    void publishFan_(const oculus_interfaces::msg::Ping & ping_msg,
                    const std::vector<uint16_t> & polar);
    /**
     *  \brief (WIP) Draw grid lines (points) on the Cartesian image.
     *  \param[in,out] image MONO16 fan image.
     *  \param[in] range_max Maximum range [m].
     *  \param[in] bearing_min Minimum bearing [rad].
     *  \param[in] bearing_max Maximum bearing [rad].
     *  \param[in] x_min x of the image origin [m].
     *  \param[in] y_min y of the image origin [m].
     *  \param[in] pixels_per_meter Image resolution.
     */
    void addGridLines(sensor_msgs::msg::Image& image,
                    double range_max,
                    double bearing_min,
                    double bearing_max,
                    double x_min,
                    double y_min,
                    double pixels_per_meter);
    /**
     *  \brief Transmission loss of the sonar signal (used for the TVG).
     *
     *  10 log10(range) + 2 alpha range: geometric divergence plus absorption on the way out and
     *  back. The theoretical divergence term is 40 log10(range); 10 log10 was found to fit best.
     *
     *  \param[in] range Range of interest [m].
     *  \param[in] alpha Absorption coefficient [dB/m] (0.3 at 1 MHz in seawater; default 0.3 in the
     *             definition).
     *  \return Transmission loss [dB].
     */                    
    float TL_M3000d_(float range, float alpha); 
};

/**
 *  \brief Compress an image losslessly as PNG (level 1, fast), keeping its bit depth.
 *  \param[in] image_msg Image (MONO16 for the sonar).
 *  \return Compressed image, format "mono16; png compressed".
 *  \throws cv_bridge::Exception on an unsupported encoding, std::runtime_error if encoding fails.
 */   
sensor_msgs::msg::CompressedImage compressImageMsg(const sensor_msgs::msg::Image & image_msg);
/**
 *  \brief MONO16 image -> 8-bit JPEG for display, scaled to its brightest pixel.
 *  \param[in] image_msg MONO16 image.
 *  \param[in] quality JPEG quality, 1 to 100.
 *  \return Compressed image, format "mono8; jpeg compressed".
 *  \throws std::runtime_error if encoding fails.
 */
sensor_msgs::msg::CompressedImage jpegMono8Msg(const sensor_msgs::msg::Image & image_msg, int quality);

#endif  // OCULUS_ROS2__SONAR_VIEWER_NODE_HPP_