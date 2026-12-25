/**
 *  \file sonar_viewer_node.cpp
 *  \brief Implementation of SonarViewer, the image helpers and the \c sonar_viewer_node executable.
 *
 *  \author oculus_ros2 contributors: ENSTA Bretagne Robotics (original Oculus ROS 2 driver,
 *          https://github.com/godardma/oculus_ros2) and Alessandro Puglisi (2026)
 *
 *  \copyright BSD 3-Clause License (license of the oculus_ros2 package, see package.xml).
 */

#include <oculus_ros2/sonar_viewer_node.hpp>

#include <oculus_driver/Oculus.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>


SonarViewer::SonarViewer()
    : Node("sonar_viewer")
{
    // Declare parameters
    this->declare_parameter<bool>("remove_agc", true);
    this->declare_parameter<bool>("apply_tvg", true);
    this->declare_parameter<double>("gain", 3000.);
    this->declare_parameter<bool>("enable_fan_grid", true);
    this->declare_parameter<bool>("flip_vertically", true);
    this->declare_parameter<double>("pixels_per_meter", 100.0);
    this->declare_parameter<int64_t>("max_fan_size_px", 2000);
    // compressed_fan_image: the fan as 8-bit JPEG, for remote display only (about 10-20x smaller
    // than the raw MONO16 fan_image). Scaled to the brightest pixel of each image.
    this->fan_jpeg_quality_ = static_cast<int>(this->declare_parameter<int64_t>("fan_jpeg_quality", 80));
    if (this->fan_jpeg_quality_ < 1 || this->fan_jpeg_quality_ > 100) {
        throw std::invalid_argument("fan_jpeg_quality must be in 1..100");
    }
    // compressed_rtheta_image: "png" = lossless 16-bit (default), "jpeg" = 8-bit for display
    // (~5x smaller, same quality setting as the fan). Read at start.
    const auto rtheta_format = this->declare_parameter<std::string>("rtheta_compressed_format", "png");
    if (rtheta_format != "png" && rtheta_format != "jpeg") {
        throw std::invalid_argument("rtheta_compressed_format must be 'png' or 'jpeg'");
    }
    this->rtheta_jpeg_ = (rtheta_format == "jpeg");

    // Initiaize node attributes from parameters
    this->remove_agc_ = this->get_parameter("remove_agc").as_bool();
    this->apply_tvg_ = this->get_parameter("apply_tvg").as_bool();
    this->gain_applied_ = this->get_parameter("gain").as_double();
    this->enable_fan_grid_ = this->get_parameter("enable_fan_grid").as_bool();
    this->flip_vertically_ = this->get_parameter("flip_vertically").as_bool();
    this->pixels_per_meter_ = this->get_parameter("pixels_per_meter").as_double();
    this->max_fan_size_px_ = this->get_parameter("max_fan_size_px").as_int();
    if (!(this->pixels_per_meter_ > 0.0) || this->max_fan_size_px_ < 0) {
        throw std::invalid_argument("pixels_per_meter must be > 0 and max_fan_size_px >= 0");
    }

    // Log current configuaration of paramters (attributes) 
    RCLCPP_INFO(this->get_logger(), "removing agc: %s", this->remove_agc_ ? "true" : "false");
    RCLCPP_INFO(this->get_logger(), "applying TVG: %s", this->apply_tvg_ ? "true" : "false");
    RCLCPP_INFO(this->get_logger(), "gain: %.1f", this->gain_applied_);
    RCLCPP_INFO(this->get_logger(), "Enable Grid in Fan View: %s", this->enable_fan_grid_ ? "true" : "false");
    RCLCPP_INFO(this->get_logger(), "Flip Sonar Image Vertically: %s", this->flip_vertically_ ? "true" : "false");
    RCLCPP_INFO(this->get_logger(), "pixels/meters in Fan View: %.1f", this->pixels_per_meter_);
    RCLCPP_INFO(this->get_logger(), "max Fan View size: %ld px (0 = no cap)", static_cast<long>(this->max_fan_size_px_));

    if (this->apply_tvg_ && !this->remove_agc_)
      RCLCPP_INFO(this->get_logger(), "Warning, if the AGC is not removed the application of the TVG is not necessary");
    
    // Publishers/Subscribers QoS
    const auto qos = rclcpp::QoS(rclcpp::KeepLast(1)).best_effort();
    //const auto qos = rclcpp::SensorDataQoS().keep_last(1);

    // Initialize ROS subscribers and Publihsers
    this->ping_subscriber_ = this->create_subscription<oculus_interfaces::msg::Ping>(
        "ping", qos, std::bind(&SonarViewer::pingCallback_, this, std::placeholders::_1));
    // Possible Multithread Implementation of the ping processing
    // this->ping_subscriber_ = this->create_subscription<oculus_interfaces::msg::Ping>(
    //     "ping", 10,
    //     [this](oculus_interfaces::msg::Ping::UniquePtr msg) {
    //         std::lock_guard<std::mutex> lock(queue_mutex_);
    //         if (ping_queue_.size() < 3) {  // drop if falling behind, don't accumulate
    //             ping_queue_.push(std::move(*msg));
    //         }
    //         queue_cv_.notify_one();
    //     });

    // processing_thread_ = std::thread(&SonarViewer::processing_loop, this);

    this->rtheta_publisher_ = this->create_publisher<sensor_msgs::msg::Image>("rtheta_image", qos);
    this->xy_publisher_ = this->create_publisher<sensor_msgs::msg::Image>("fan_image", qos);
    this->rtheta_compressed_publisher_ = this->create_publisher<sensor_msgs::msg::CompressedImage>("compressed_rtheta_image", qos);
    this->xy_compressed_publisher_ = this->create_publisher<sensor_msgs::msg::CompressedImage>("compressed_fan_image", qos);

    this->callback_handle_ = this->add_on_set_parameters_callback(
        std::bind(&SonarViewer::parametersCallback_, this, std::placeholders::_1));
}

SonarViewer::~SonarViewer()
{
    // Possible Multithread Implementation of the ping processing
    // quit_ = true;
    // queue_cv_.notify_all();
    // if (processing_thread_.joinable())
    //     processing_thread_.join();
    RCLCPP_INFO(this->get_logger(), "Shutting down Sonar Viewer");
}

rcl_interfaces::msg::SetParametersResult SonarViewer::parametersCallback_(
        const std::vector<rclcpp::Parameter> &parameters)
{
    rcl_interfaces::msg::SetParametersResult result;
    result.successful = true;
    result.reason = "success";
    RCLCPP_INFO(this->get_logger(), "Updating parameters");
    for (const auto &param: parameters)
    {
        if ((param.get_name() == "pixels_per_meter" && !(param.as_double() > 0.0)) ||
            (param.get_name() == "max_fan_size_px" && param.as_int() < 0))
        {
            result.successful = false;
            result.reason = param.get_name() + " out of range (pixels_per_meter > 0, max_fan_size_px >= 0)";
            return result;
        }
    }
    // Update the node configuration from the parameters reconfguration
    for (const auto &param: parameters)
    {
        if (param.get_name() == "remove_agc")
        {
            RCLCPP_INFO_STREAM(this->get_logger(), "Updating remove_agc from " << this->remove_agc_ << " to " << param.as_bool() << std::endl);
            this->remove_agc_ = param.as_bool();
        }
        else if (param.get_name() == "apply_tvg")
        {
            RCLCPP_INFO_STREAM(this->get_logger(), "Updating apply_tvg_ from " << this->apply_tvg_ << " to " << param.as_bool() << std::endl);
            this->apply_tvg_  = param.as_bool();
        }
        else if (param.get_name() == "gain")
        {
            RCLCPP_INFO_STREAM(this->get_logger(), "Updating gain from " << this->gain_applied_ << " to " << param.as_double() << std::endl);
            this->gain_applied_ = param.as_double();
        }
        else if (param.get_name() == "pixels_per_meter")
        {
            RCLCPP_INFO_STREAM(this->get_logger(), "Updating pixels_per_meter_ from " << this->pixels_per_meter_ << " to " << param.as_double() << std::endl);
            this->pixels_per_meter_ = param.as_double();
        }
        else if (param.get_name() == "enable_fan_grid")
        {
            RCLCPP_INFO_STREAM(this->get_logger(), "Updating enable_fan_grid_ from " << this->enable_fan_grid_ << " to " << param.as_bool() << std::endl);
            this->enable_fan_grid_ = param.as_bool();
        }
        else if (param.get_name() == "max_fan_size_px")
        {
            RCLCPP_INFO_STREAM(this->get_logger(), "Updating max_fan_size_px from " << this->max_fan_size_px_ << " to " << param.as_int() << std::endl);
            this->max_fan_size_px_ = param.as_int();
        }
        else if (param.get_name() == "flip_vertically")
        {
            RCLCPP_INFO_STREAM(this->get_logger(), "Updating enable_fan_grid_ from " << this->flip_vertically_ << " to " << param.as_bool() << std::endl);
            this->flip_vertically_ = param.as_bool();
        }
    }
    return result;
}

// Possible Multithread Implementation of the ping processing
// void SonarViewer::processing_loop()
// {
//     while (!quit_) {
//         oculus_interfaces::msg::Ping msg;
//         {
//             std::unique_lock<std::mutex> lock(queue_mutex_);
//             queue_cv_.wait(lock, [this] { return !ping_queue_.empty() || quit_; });
//             if (quit_) break;
//             msg = std::move(ping_queue_.front());
//             ping_queue_.pop();
//         }
//         pingCallback_(msg);  // heavy processing now off the executor thread
//     }
// }

float SonarViewer::TL_M3000d_(float range, float alpha = 0.3)
{
    // the first term stand for the geometrical divergece, and the second term stands for the absorption in the water
    // theorical transmission loss should be 40log10(range) + 2.0*alpha*range;
    // The factor of two in the absorption loss is related to the double route of sound (go and echo) 
    // here we use 10log10(range) as it was found to fit best. This difference could be explained by the amplification etc done by the sonar prior to the gain application
    return 10.0*log10(range) + 2.0*alpha*range;
}

namespace
{
static_assert(__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__, "MONO16 rows are copied as little-endian");

/**
 *  \brief imageOffset read from the Oculus ping header at the start of ping_data (ping_data holds
 *         the whole Oculus network message) (SON-08).
 *  \param[in] d ping_data of the message.
 *  \return The image offset [bytes], or -1 when the header cannot be read.
 */
int64_t imageOffsetFromHeader(const std::vector<uint8_t> & d)
{
    if (d.size() < sizeof(OculusMessageHeader)) {
        return -1;
    }
    OculusMessageHeader head;
    std::memcpy(&head, d.data(), sizeof(head));
    if (head.msgVersion == 2) {
        if (d.size() < sizeof(OculusSimplePingResult2)) {
            return -1;
        }
        OculusSimplePingResult2 m;
        std::memcpy(&m, d.data(), sizeof(m));
        return m.imageOffset;
    }
    if (d.size() < sizeof(OculusSimplePingResult)) {
        return -1;
    }
    OculusSimplePingResult m;
    std::memcpy(&m, d.data(), sizeof(m));
    return m.imageOffset;
}
}  // namespace

void SonarViewer::pingCallback_(const oculus_interfaces::msg::Ping & ping_msg)
{
    // Nobody listens: skip all the work (SON-09). A bag recorder counts as a subscriber.
    const bool want_rtheta = rtheta_publisher_->get_subscription_count() > 0;
    const bool want_compressed = rtheta_compressed_publisher_->get_subscription_count() > 0;
    const bool want_fan = xy_publisher_->get_subscription_count() > 0 ||
                          xy_compressed_publisher_->get_subscription_count() > 0;
    if (!want_rtheta && !want_compressed && !want_fan) {
        return;
    }

    // Layout from the message fields instead of hard-coded constants (SON-08).
    const int height = ping_msg.n_ranges;
    const int width = ping_msg.n_beams;
    const std::size_t sample_size = ping_msg.sample_size;
    const std::size_t gain_bytes = ping_msg.has_gains ? 4 : 0;
    const std::size_t min_step = static_cast<std::size_t>(width) * sample_size + gain_bytes;
    const std::size_t step = ping_msg.step != 0 ? ping_msg.step : min_step;
    const std::vector<uint8_t> & d = ping_msg.ping_data;

    if (height <= 0 || width < 2 || (sample_size != 1 && sample_size != 2) || step < min_step ||
        ping_msg.bearings.size() < static_cast<std::size_t>(width) ||
        !(ping_msg.range_resolution > 0.0) || !(ping_msg.range > 0.0))
    {
        RCLCPP_WARN_THROTTLE(this->get_logger(), *this->get_clock(), 5000,
            "Dropping ping %u: unsupported layout (n_ranges %d, n_beams %d, sample_size %zu, step %zu, "
            "gains %d, bearings %zu, range %.2f, range_resolution %.4f)",
            ping_msg.ping_id, height, width, sample_size, step, ping_msg.has_gains ? 1 : 0,
            ping_msg.bearings.size(), ping_msg.range, ping_msg.range_resolution);
        return;
    }

    if (sample_size != last_sample_size_) {
        RCLCPP_INFO(this->get_logger(), "Pings with %zu-bit samples%s", 8 * sample_size,
            sample_size == 1 ? " (multiplied by 256 to the 16-bit range)" : "");
        last_sample_size_ = sample_size;
    }

    const std::size_t image_bytes = static_cast<std::size_t>(height) * step;
    int64_t offset = imageOffsetFromHeader(d);
    if (offset < 0 || static_cast<std::size_t>(offset) + image_bytes > d.size()) {
        // Header unreadable or inconsistent with n_ranges*step: the image is the tail of the message.
        const int64_t tail = d.size() >= image_bytes ? static_cast<int64_t>(d.size() - image_bytes) : -1;
        RCLCPP_WARN_THROTTLE(this->get_logger(), *this->get_clock(), 10000,
            "Ping %u: image offset from header (%ld) does not fit %zu bytes of image in %zu bytes; using %ld",
            ping_msg.ping_id, static_cast<long>(offset), image_bytes, d.size(), static_cast<long>(tail));
        offset = tail;
    }
    if (offset < 0) {
        RCLCPP_WARN_THROTTLE(this->get_logger(), *this->get_clock(), 5000,
            "Dropping ping %u: ping_data (%zu bytes) is smaller than the image (%zu bytes)",
            ping_msg.ping_id, d.size(), image_bytes);
        return;
    }
    const uint8_t * img = d.data() + offset;

    // Gain processing, row by row, into the reused polar buffer (no per-row allocation).
    polar_.resize(static_cast<std::size_t>(height) * width);
    const float r_max = static_cast<float>(ping_msg.range);
    const float r_min = 0.1f;   // see documentation of the sonar
    // salt/fresh water absorption (same values): 0.4-0.5 dB/m at 1.2 MHz (2.0-2.5 dB/m at 3.0 MHz)
    const float alpha = 0.4f;
    for (int i = 0; i < height; ++i) {
        const uint8_t * row = img + static_cast<std::size_t>(i) * step;

        // Base gain
        float gain_i = static_cast<float>(this->gain_applied_);

        // Eventually remove the gain applied by the sonar (needs the per-row gain)
        if (this->remove_agc_ && gain_bytes > 0) {
            const uint32_t agc = static_cast<uint32_t>(row[0]) | (static_cast<uint32_t>(row[1]) << 8) |
                (static_cast<uint32_t>(row[2]) << 16) | (static_cast<uint32_t>(row[3]) << 24);
            if (agc > 0) {
                gain_i /= std::sqrt(static_cast<float>(agc));
            }
        }

        // Compensation of transmission loss. Clamped beyond 2.5 m to avoid over-amplification of
        // noise at far ranges, where S/N is low and the AGC is dominant.
        if (this->apply_tvg_) {
            const float r = r_min + (r_max - r_min) * (static_cast<float>(i) / static_cast<float>(height));
            const float TL = (r < 2.5f) ? TL_M3000d_(r, alpha) : TL_M3000d_(2.5f, alpha);
            gain_i *= std::pow(10.0f, TL / 10.0f);   // to linear gain
        }

        const uint8_t * px = row + gain_bytes;
        uint16_t * out = polar_.data() + static_cast<std::size_t>(i) * width;
        for (int j = 0; j < width; ++j) {
            // 16-bit samples are little-endian; 8-bit samples are scaled to the 16-bit range
            const float raw = (sample_size == 2) ?
                static_cast<float>(static_cast<uint16_t>(px[2 * j]) | (static_cast<uint16_t>(px[2 * j + 1]) << 8)) :
                static_cast<float>(px[j]) * 256.0f;
            const float v = raw * gain_i;
            out[j] = (v < 65535.0f) ? static_cast<uint16_t>(v > 0.0f ? v : 0.0f) : 65535;
        }
    }

    // Cartesian image from the unflipped polar image
    if (want_fan) {
        this->publishFan_(ping_msg, polar_);
    }

    if (!want_rtheta && !want_compressed) {
        return;
    }
    sensor_msgs::msg::Image rtheta_image;
    rtheta_image.header = ping_msg.header;
    rtheta_image.height = height;
    rtheta_image.width = width;
    rtheta_image.encoding = sensor_msgs::image_encodings::MONO16;
    rtheta_image.is_bigendian = 0;
    rtheta_image.step = 2 * width;
    rtheta_image.data.resize(static_cast<std::size_t>(height) * rtheta_image.step);
    for (int row = 0; row < height; ++row) {
        const int src_row = this->flip_vertically_ ? height - 1 - row : row;   // optional vertical flip
        std::memcpy(rtheta_image.data.data() + static_cast<std::size_t>(row) * rtheta_image.step,
                    polar_.data() + static_cast<std::size_t>(src_row) * width, rtheta_image.step);
    }

    if (want_compressed) {
        try {
            rtheta_compressed_publisher_->publish(
                this->rtheta_jpeg_ ? jpegMono8Msg(rtheta_image, this->fan_jpeg_quality_)
                                   : compressImageMsg(rtheta_image));
        } catch (const std::exception & e) {
            RCLCPP_WARN_THROTTLE(this->get_logger(), *this->get_clock(), 5000,
                "Compressed rtheta image skipped: %s", e.what());
        }
    }
    if (want_rtheta) {
        rtheta_publisher_->publish(std::move(rtheta_image));
    }
}


void SonarViewer::publishFan_(const oculus_interfaces::msg::Ping & ping_msg,
  const std::vector<uint16_t> & polar)
{
    // Initialize cartesian image
    auto fan_image = sensor_msgs::msg::Image();
    fan_image.header = ping_msg.header;
    fan_image.encoding = sensor_msgs::image_encodings::MONO16;

    // Extract polar image parameters (validated by pingCallback_)
    const int n_ranges = ping_msg.n_ranges;
    const int n_beams = ping_msg.n_beams;
    const double range_max = ping_msg.range;
    const double range_resolution = ping_msg.range_resolution;

    // Convert bearings from 100th of a degree to radians (see Ping.msg)
    std::vector<double> bearings_rad(n_beams);
    for (int i = 0; i < n_beams; i++) {
        bearings_rad[i] = ping_msg.bearings[i] * 0.01 * M_PI / 180.0;
    }

    // Get angular limits
    const double bearing_min = *std::min_element(bearings_rad.begin(), bearings_rad.end());
    const double bearing_max = *std::max_element(bearings_rad.begin(), bearings_rad.end());

    // Cartesian limits
    const double r_max = range_max;
    const double x_min = r_max * std::sin(bearing_min);
    const double x_max = r_max * std::sin(bearing_max);
    const double y_min = 0.0;   // Assuming sonar looks forward
    const double y_max = r_max;

    // Image size; pixels_per_meter is reduced for this ping when the image would exceed the cap
    // (SON-10: at 30-40 m and 100 px/m the image would be several thousand pixels per side).
    double ppm = this->pixels_per_meter_;
    const double span = std::max(x_max - x_min, y_max - y_min);
    if (this->max_fan_size_px_ > 0 && span * ppm > static_cast<double>(this->max_fan_size_px_)) {
        ppm = static_cast<double>(this->max_fan_size_px_) / span;
    }
    int width = static_cast<int>(std::ceil((x_max - x_min) * ppm));
    int height = static_cast<int>(std::ceil((y_max - y_min) * ppm));

    // Ensure even dimensions
    if (width % 2 != 0) width++;
    if (height % 2 != 0) height++;
    if (width <= 0 || height <= 0) {
        return;
    }

    fan_image.width = width;
    fan_image.height = height;
    fan_image.is_bigendian = 0;
    fan_image.step = 2 * width;   // 2 bytes per pixel for MONO16

    std::vector<uint16_t> cart_data(static_cast<std::size_t>(width) * height, 0);
    const uint16_t * polar_data = polar.data();

    // INVERSE TRANSFORMATION (Polar -> Cartesian): for each pixel of the Cartesian image, find
    // the corresponding polar coordinates and interpolate bilinearly.
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            // Convert pixel coordinates to metric coordinates
            const double x_m = x / ppm + x_min;
            const double y_m = (height - 1 - y) / ppm + y_min;   // Flip y-axis because of image convention

            const double range = std::sqrt(x_m * x_m + y_m * y_m);
            const double bearing = std::atan2(x_m, y_m);   // theta cw wrt y axis for a forward-looking sonar

            if (range > range_max || range < 0.1 ||
                bearing < bearing_min || bearing > bearing_max) {
                continue;   // Leave as zero
            }

            const double range_idx_f = range / range_resolution;
            const int range_idx = static_cast<int>(range_idx_f);
            if (range_idx < 0 || range_idx >= n_ranges - 1) {
                continue;
            }

            // Binary search of the two beams around the bearing (bearings are not uniform)
            int beam_idx_lower = 0;
            int beam_idx_upper = n_beams - 1;
            while (beam_idx_upper - beam_idx_lower > 1) {
                const int mid = (beam_idx_lower + beam_idx_upper) / 2;
                if (bearings_rad[mid] < bearing) {
                    beam_idx_lower = mid;
                } else {
                    beam_idx_upper = mid;
                }
            }

            const double range_frac = range_idx_f - range_idx;
            double bearing_frac = 0.0;
            if (beam_idx_upper > beam_idx_lower &&
                bearings_rad[beam_idx_upper] != bearings_rad[beam_idx_lower]) {
                bearing_frac = (bearing - bearings_rad[beam_idx_lower]) /
                               (bearings_rad[beam_idx_upper] - bearings_rad[beam_idx_lower]);
            }
            bearing_frac = std::max(0.0, std::min(1.0, bearing_frac));

            const uint16_t p00 = polar_data[range_idx * n_beams + beam_idx_lower];
            const uint16_t p01 = polar_data[range_idx * n_beams + beam_idx_upper];
            const uint16_t p10 = polar_data[(range_idx + 1) * n_beams + beam_idx_lower];
            const uint16_t p11 = polar_data[(range_idx + 1) * n_beams + beam_idx_upper];

            const double val = (1.0 - range_frac) * ((1.0 - bearing_frac) * p00 + bearing_frac * p01) +
                               range_frac * ((1.0 - bearing_frac) * p10 + bearing_frac * p11);

            cart_data[static_cast<std::size_t>(y) * width + x] = static_cast<uint16_t>(val);
        }
    }

    // MONO16 little-endian; flip vertically unless flip_vertically_ (the polar image is
    // considered flipped by default)
    fan_image.data.resize(static_cast<std::size_t>(height) * fan_image.step);
    for (int row = 0; row < height; ++row) {
        const int src_row = this->flip_vertically_ ? row : height - 1 - row;
        std::memcpy(fan_image.data.data() + static_cast<std::size_t>(row) * fan_image.step,
                    cart_data.data() + static_cast<std::size_t>(src_row) * width, fan_image.step);
    }

    // Add grid lines
    if (this->enable_fan_grid_) {
        addGridLines(fan_image, range_max, bearing_min, bearing_max, x_min, y_min, ppm);
    }

    if (xy_compressed_publisher_->get_subscription_count() > 0) {
        try {
            xy_compressed_publisher_->publish(jpegMono8Msg(fan_image, this->fan_jpeg_quality_));
        } catch (const std::exception & e) {
            RCLCPP_WARN_THROTTLE(this->get_logger(), *this->get_clock(), 5000,
                "Compressed fan image skipped: %s", e.what());
        }
    }
    if (xy_publisher_->get_subscription_count() > 0) {
        xy_publisher_->publish(std::move(fan_image));
    }
}


// (WIP) Grid lines (points) on the cartesian image
void SonarViewer::addGridLines(sensor_msgs::msg::Image& image,
                                   double range_max,
                                   double bearing_min,
                                   double bearing_max,
                                   double x_min,
                                   double y_min,
                                   double pixels_per_meter)
{
    uint16_t* data = reinterpret_cast<uint16_t*>(image.data.data());
    const int width = image.width;
    const int height = image.height;

    const uint16_t grid_color = 40000;   // Brighter for better visibility

    // Range arcs
    double range_interval;
    if (range_max <= 5.0) {
        range_interval = 0.5;
    } else if (range_max <= 10.0) {
        range_interval = 1.0;
    } else if (range_max <= 50.0) {
        range_interval = 5.0;
    } else {
        range_interval = 10.0;
    }

    for (double r = range_interval; r <= range_max; r += range_interval) {
        for (double theta = bearing_min; theta <= bearing_max; theta += 0.005) {
            const double x_m = r * std::sin(theta);
            const double y_m = r * std::cos(theta);

            const int x_pix = static_cast<int>((x_m - x_min) * pixels_per_meter);
            const int y_pix = height - 1 - static_cast<int>((y_m - y_min) * pixels_per_meter);

            if (x_pix >= 0 && x_pix < width && y_pix >= 0 && y_pix < height) {
                data[y_pix * width + x_pix] = grid_color;
            }
        }
    }

    // Bearing lines every 10 degrees
    const double bearing_interval = 10.0 * M_PI / 180.0;
    for (double theta = std::ceil(bearing_min / bearing_interval) * bearing_interval;
         theta <= bearing_max;
         theta += bearing_interval) {
        for (double r = 0.1; r <= range_max; r += 0.05) {
            const double x_m = r * std::sin(theta);
            const double y_m = r * std::cos(theta);

            const int x_pix = static_cast<int>((x_m - x_min) * pixels_per_meter);
            const int y_pix = height - 1 - static_cast<int>((y_m - y_min) * pixels_per_meter);

            if (x_pix >= 0 && x_pix < width && y_pix >= 0 && y_pix < height) {
                data[y_pix * width + x_pix] = grid_color;
            }
        }
    }
}


sensor_msgs::msg::CompressedImage compressImageMsg(const sensor_msgs::msg::Image & image_msg)
{
    // Wrap the ROS buffer (no copy); throws cv_bridge::Exception on a bad encoding, which the
    // caller catches and logs.
    cv_bridge::CvImageConstPtr cv_ptr = cv_bridge::toCvShare(image_msg, nullptr, image_msg.encoding);

    // PNG: lossless for 16-bit images and much faster than JPEG2000 (SON-09). Level 1 = fast.
    std::vector<uchar> compressed_data;
    const std::vector<int> compression_params = {cv::IMWRITE_PNG_COMPRESSION, 1};
    const std::string format = "png";
    if (!cv::imencode("." + format, cv_ptr->image, compressed_data, compression_params)) {
        throw std::runtime_error("Failed to compress image using OpenCV");
    }

    sensor_msgs::msg::CompressedImage compressed_msg;
    compressed_msg.header = image_msg.header;
    compressed_msg.format = "mono16; png compressed";
    compressed_msg.data = std::move(compressed_data);

    return compressed_msg;
}

/**
 *  \brief Entry point: spin SonarViewer; an invalid parameter is logged as FATAL.
 *  \param[in] argc Argument count (ROS arguments included).
 *  \param[in] argv Argument vector.
 *  \return 0 on a normal shutdown, 1 on a fatal error.
 */
int main(int argc, char * argv[])
{
    rclcpp::init(argc, argv);
    int rc = 0;
    try {
        rclcpp::spin(std::make_shared<SonarViewer>());
    } catch (const std::exception & e) {
        RCLCPP_FATAL(rclcpp::get_logger("sonar_viewer"), "Sonar viewer terminated: %s", e.what());
        rc = 1;
    }
    if (rclcpp::ok()) {
        rclcpp::shutdown();
    }
    return rc;
}


sensor_msgs::msg::CompressedImage jpegMono8Msg(const sensor_msgs::msg::Image & image_msg, int quality)
{
    // Wrap the MONO16 buffer (no copy), scale to 8 bits on the brightest pixel, encode JPEG
    const cv::Mat img16(static_cast<int>(image_msg.height), static_cast<int>(image_msg.width),
                        CV_16UC1, const_cast<uint8_t *>(image_msg.data.data()), image_msg.step);
    double max_val = 0.0;
    cv::minMaxLoc(img16, nullptr, &max_val);
    cv::Mat img8;
    img16.convertTo(img8, CV_8U, max_val > 0.0 ? 255.0 / max_val : 0.0);

    sensor_msgs::msg::CompressedImage compressed_msg;
    compressed_msg.header = image_msg.header;
    compressed_msg.format = "mono8; jpeg compressed";
    const std::vector<int> params = {cv::IMWRITE_JPEG_QUALITY, quality};
    if (!cv::imencode(".jpg", img8, compressed_msg.data, params)) {
        throw std::runtime_error("JPEG encoding failed");
    }
    return compressed_msg;
}
