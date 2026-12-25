/**
 *  \file Recorder.h
 *  \brief Writer and reader of .oculus files (Blueprint Subsea ViewPoint log format).
 *
 *  A file is a blueprint::LogHeader followed by items, each a blueprint::LogItem and its payload.
 *  The Recorder writes each message as an rt_oculusSonar item (the raw message bytes) followed by
 *  an rt_oculusSonarStamp item (Recorder::TimeStamp with the reception stamp).
 *
 *  \author ENSTA Bretagne Robotics, Pierre Narvor (original oculus_driver library,
 *          https://github.com/ENSTABretagneRobotics/oculus_driver); adapted for the M3000d and the
 *          Barreleye payload by Alessandro Puglisi (2026)
 *
 *  \copyright GNU General Public License v3 or later, as the rest of the oculus_driver library
 *             (Copyright (C) 2020 ENSTA-Bretagne); this file carries no notice of its own.
 */

#ifndef _DEF_OCULUS_DRIVER_RECORDER_H_
#define _DEF_OCULUS_DRIVER_RECORDER_H_

#include <fstream>
#include <memory>
#include <chrono>
#include <sstream>

#include <oculus_driver/OculusMessage.h>

namespace oculus {

/** \brief Structures of the Blueprint Subsea log file format (from the Blueprint SDK). */
namespace blueprint {

// // these are taken as-is from Blueprint SDK
// struct RmLogHeader
// {
// public:
//   unsigned       fileHeader;   // Fixed 4 byte header ident type
//   unsigned       sizeHeader;   // Size of this structure
//   char           source[16];   // 12 character max source identifier
//   unsigned short version;      // File version type
//   unsigned short encryption;   // Encryption style (0 = none)
//   qint64         key;          // Possibly saved encryption key (0 otherwise)
//   double         time;         // Time of file creation
// };
//
// // ----------------------------------------------------------------------------
// // The post-ping fire message received back from the sonar ???
// struct RmLogItem
// {
// public:
//   unsigned       itemHeader;   // Fixed 4 byte header byte
//   unsigned       sizeHeader;   // Size of this structure
//   unsigned short type;         // Identifer for the contained data type
//   unsigned short version;      // Version for the data type
//   double         time;         // Time item creation
//   unsigned short compression;  // Compression type 0 = none, 1 = qCompress
//   unsigned       originalSize; // Size of the payload prior to any compression
//   unsigned       payloadSize;  // Size of the following payload
// };

// Replacing with fixed size types to avoid discrepancies between platforms.
// Unchecked alignment still an issue (probably)
/** \brief File header of a .oculus file. */
struct LogHeader
{
    uint32_t fileHeader;   ///< Fixed 4 byte header ident type
    uint32_t sizeHeader;   ///< Size of this structure
    char     source[16];   ///< 12 character max source identifier
    uint16_t version;      ///< File version type
    uint16_t encryption;   ///< Encryption style (0 = none)
    int64_t  key;          ///< Possibly saved encryption key (0 otherwise)
    double   time;         ///< Time of file creation
};

/** \brief Header of one item of a .oculus file, followed by its payload. */
struct LogItem
{
    uint32_t itemHeader;   ///< Fixed 4 byte header byte
    uint32_t sizeHeader;   ///< Size of this structure
    uint16_t type;         ///< Identifer for the contained data type
    uint16_t version;      ///< Version for the data type
    double   time;         ///< Time item creation
    uint16_t compression;  ///< Compression type 0 = none, 1 = qCompress
    uint32_t originalSize; ///< Size of the payload prior to any compression
    uint32_t payloadSize;  ///< Size of the following payload
};

/** \brief Item types (LogItem::type); this library writes and reads rt_oculusSonar and rt_oculusSonarStamp. */
enum RecordTypes
{
    rt_settings          = 1,    ///< RmSettingsLogger packet
    rt_serialPort        = 2,    ///< Raw serial string - version contains the port number
    rt_oculusSonar       = 10,   ///< Raw oculus sonar data
    rt_blueviewSonar     = 11,   ///< Blueview data log image (raw)
    rt_rawVideo          = 12,   ///< Raw video logg
    rt_h264Video         = 13,   ///< H264 compresses video log
    rt_apBattery         = 14,   ///< ApBattery structure
    rt_apMissionProgress = 15,   ///< ApMissionProgress structure
    rt_nortekDVL         = 16,   ///< The complete Nortek DVL structure
    rt_apNavData         = 17,   ///< ApNavData structures
    rt_apDvlData         = 18,   ///< ApDvlData structures
    rt_apAhrsData        = 19,   ///< ApAhrsData structure
    rt_apSonarHeader     = 20,   ///< ApSonarHeader followed by image
    rt_rawSonarImage     = 21,   ///< Raw sonar image
    rt_ahrsMtData2       = 22,   ///< XSens MtData2 message
    rt_apVehicleInfo     = 23,   ///< Artemis ApVehicleInfo structures
    rt_apMarker          = 24,   ///< ApMarker structure
    rt_apGeoImageHeader  = 25,   ///< ApGeoImageHeader
    rt_apGeoImageData    = 26,   ///< ApGeoImage data of image
    rt_sbgData           = 30,   ///< SBG compass data message
    rt_ocViewInfo        = 500,  ///< Oculus view information
    rt_oculusSonarStamp  = 1010  ///< Recorder::TimeStamp of the preceding rt_oculusSonar item (this library).
};

}

/**
 *  \class Recorder
 *  \brief Writes Oculus messages to a .oculus file.
 */
class Recorder
{
    public:

    static constexpr uint32_t    FileMagicNumber = 0x11223344;  ///< LogHeader::fileHeader value.
    static constexpr uint32_t    ItemMagicNumber = 0xaabbccdd;  ///< LogItem::itemHeader value.
    static constexpr const char* SourceId        = "Oculus";    ///< LogHeader::source value.

    // nanoseconds not necessary but ROS compatible
    /** \brief Reception stamp stored in rt_oculusSonarStamp items (seconds + nanoseconds, ROS-like). */
    struct TimeStamp {
        uint64_t seconds;      ///< Seconds since the epoch.
        uint64_t nanoseconds;  ///< Nanoseconds within the second.

        /** \brief Stamp from a message time point. \param[in] other Time point. \return The stamp. */
        static TimeStamp from_sonar_stamp(const Message::TimePoint& other) {
            return TimeStamp() = other;
        }

        /** \brief Convert back to a message time point. \return The time point. */
        Message::TimePoint to_sonar_stamp() const {
            uint64_t nanos = 1000000000*this->seconds + this->nanoseconds;
            return Message::TimePoint(std::chrono::nanoseconds(nanos));
        }

        /** \brief Set from a message time point. \param[in] stamp Time point. \return *this. */
        TimeStamp& operator=(const Message::TimePoint& stamp) {
            this->nanoseconds = std::chrono::duration_cast<std::chrono::nanoseconds>(
                stamp.time_since_epoch()).count();
            this->seconds      = this->nanoseconds / 1000000000;
            this->nanoseconds -= 1000000000*this->seconds;
            return *this;
        }

        /** \brief Stamp in seconds. \tparam T Result type. \return Seconds since the epoch. */
        template <typename T>
        T to_seconds() const { return (T)seconds + 1.0e-9*nanoseconds; }
    };

    protected:

    std::string           filename_;  ///< Output file name (not set).
    mutable std::ofstream file_;      ///< Output file.

    public:

    /** \brief Recorder without file. */
    Recorder();
    /** \brief Close the file if open. */
    ~Recorder();

    /**
     *  \brief Create (or truncate) a file and write its header.
     *  \param[in] filename Output file.
     *  \param[in] force Not used (an existing file is always overwritten).
     *  \throws std::runtime_error if the file cannot be opened.
     */
    void open(const std::string& filename, bool force = false);
    /** \brief Close the file. */
    void close();
    /** \brief File state. \return True if a file is open. */
    bool is_open() const { return file_.is_open(); }

    /**
     *  \brief Write one item.
     *  \param[in] header Item header (payloadSize bytes follow).
     *  \param[in] data Item payload.
     *  \return Bytes written, 0 if no file is open.
     */
    std::size_t write(const blueprint::LogItem& header,
                      const uint8_t* data) const;
    /**
     *  \brief Write a message and its reception stamp (two items).
     *  \param[in] message Message.
     *  \return Bytes written, 0 if no file is open.
     */
    std::size_t write(const Message& message) const;
    /** \brief Same as write(const Message&) const. \param[in] message Message. \return Bytes written. */
    std::size_t write(const Message::ConstPtr& message) const {
        return this->write(*message);
    }
};

/**
 *  \class FileReader
 *  \brief Reads the messages of a .oculus file (written by Recorder or by Oculus ViewPoint).
 *
 *  The reader always holds the header of the next item (next_item_header()); a type of 0 means
 *  the end of the file.
 */
class FileReader
{
    public:

    static constexpr uint32_t FileMagicNumber = Recorder::FileMagicNumber;  ///< Expected LogHeader::fileHeader.
    static constexpr uint32_t ItemMagicNumber = Recorder::ItemMagicNumber;  ///< Expected LogItem::itemHeader.

    using TimeStamp = Recorder::TimeStamp;  ///< Stamp stored after each message.

    /**
     *  \brief Check the file header (warns if the version is not 1).
     *  \param[in] header File header.
     *  \return True.
     *  \throws std::runtime_error on a wrong magic number or an encrypted file.
     */
    bool check_file_header(const blueprint::LogHeader& header);

    protected:

    std::string                filename_;      ///< Input file name.
    mutable std::ifstream      file_;          ///< Input file.
    mutable blueprint::LogItem nextItem_;      ///< Header of the next item (type 0 at the end).
    mutable std::size_t        itemPosition_;  ///< File position of the next item.
    blueprint::LogHeader       fileHeader_;    ///< File header.

    Message::Ptr message_;  ///< Message buffer, reused by read_next_message().

    /**
     *  \brief Read the next item header into nextItem_ (zeroed at the end of the file).
     *  \throws std::runtime_error on a read error before the end of the file.
     */
    void read_next_header() const;

    public:

    /**
     *  \brief Open a file and read its header.
     *  \param[in] filename .oculus file.
     *  \throws std::runtime_error if the file cannot be opened or is not valid.
     */
    FileReader(const std::string& filename);
    /** \brief Close the file. */
    ~FileReader();

    /**
     *  \brief Open a file, check its header and read the first item header.
     *  \param[in] filename .oculus file.
     *  \throws std::runtime_error if the file cannot be opened or is not valid.
     */
    void open(const std::string& filename);
    void close()         { file_.close(); }        ///< Close the file.
    bool is_open() const { return file_.is_open(); }  ///< \return True if a file is open.
    /** \brief Go back to the first item. */
    void rewind();

    const blueprint::LogHeader& file_header() const { return fileHeader_; }  ///< \return File header.

    std::size_t current_item_position() const { return itemPosition_; }  ///< \return File position of the next item.
    
    const blueprint::LogItem& next_item_header() const { return nextItem_; }  ///< \return Header of the next item.
    /**
     *  \brief Read the payload of the next item.
     *  \param[out] dst Destination, at least next_item_header().payloadSize bytes.
     *  \return File position of the item read, 0 at the end of the file.
     *  \throws std::runtime_error on a read error.
     */
    std::size_t read_next_item(uint8_t* dst) const; // data is assumed to have been reserved
                                                    // using size given in next_item_header
    /**
     *  \brief Skip the next item.
     *  \return File position of the item skipped, 0 at the end of the file.
     *  \throws std::runtime_error on a seek error.
     */
    std::size_t jump_item() const;

    // These are for convenience
    /**
     *  \brief Read the payload of the next item into a vector (resized).
     *  \param[out] dst Destination.
     *  \return File position of the item read, 0 at the end of the file.
     */
    std::size_t read_next_item(std::vector<uint8_t>& dst) const;

    /**
     *  \brief Read the next sonar message, skipping other items.
     *
     *  Its stamp is the following rt_oculusSonarStamp item if present, else the item time.
     *  \return The message, or nullptr at the end of the file.
     *  \warning The same buffer is returned on every call: copy the message to keep it.
     */
    Message::ConstPtr     read_next_message() const;
    /**
     *  \brief Read the next ping result, skipping other messages.
     *  \return The ping, or nullptr at the end of the file.
     */
    PingMessage::ConstPtr read_next_ping()    const;
};

} // namespace oculus

#endif //_DEF_OCULUS_DRIVER_RECORDER_H_


