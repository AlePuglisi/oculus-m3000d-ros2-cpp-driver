/******************************************************************************
 * oculus_driver driver library for Blueprint Subsea Oculus sonar.
 * Copyright (C) 2020 ENSTA-Bretagne
 * 
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 * 
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 * 
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 *****************************************************************************/

/******************************************************************************
 * Alessandro Puglisi - RSM,LIRMM - 2026
 * Oculus M3000d Driver Update (C++, ROS2)
 * This header define all the useful data structures to wrap the sonar messages,
 * on top of the Oculus.h basic structures.
******************************************************************************/

/**
 *  \file OculusMessage.h
 *  \brief Message containers: a raw Oculus message (Message) and a typed view of ping results
 *         (PingMessage, over PingWrapper1 or PingWrapper2 depending on the message version).
 *
 *  \author ENSTA Bretagne Robotics, Pierre Narvor (original oculus_driver library,
 *          https://github.com/ENSTABretagneRobotics/oculus_driver); adapted for the M3000d and the
 *          Barreleye payload by Alessandro Puglisi (2026)
 *
 *  \copyright GNU General Public License v3 or later, Copyright (C) 2020 ENSTA-Bretagne (full
 *             notice above).
 */

#ifndef _DEF_OCULUS_DRIVER_OCULUS_MESSAGE_H_
#define _DEF_OCULUS_DRIVER_OCULUS_MESSAGE_H_

#include <vector>
#include <chrono>
#include <cstring>

#include <oculus_driver/Oculus.h>
#include <oculus_driver/utils.h>

namespace oculus {

// Forward declaration for friend class declarations
class SonarClient;
class FileReader;

/**
 *  \class Message
 *  \brief One complete Oculus message: header, raw bytes (header included) and reception stamp.
 *
 *  Only SonarClient and FileReader can modify it, to keep header_ and data_ consistent.
 */
class Message
{
    public:

    // Only the SonarClient and FileReader classes are able to modify this
    // type. This is to ensure consistency between the header_ and data_
    // fields.
    friend class SonarClient;
    friend class FileReader;

    using Ptr        = std::shared_ptr<Message>;        ///< Shared pointer.
    using ConstPtr   = std::shared_ptr<const Message>;  ///< Shared pointer to const.

    using TimeSource = std::chrono::system_clock;  ///< Clock of the reception stamps.
    using TimePoint  = typename std::invoke_result<decltype(&TimeSource::now)>::type;  ///< Reception stamp.

    protected:
    
    TimePoint            timestamp_;  ///< Reception time of the header (system clock), or the recorded stamp.
    OculusMessageHeader  header_;     ///< Message header.
    std::vector<uint8_t> data_;       ///< Whole message bytes, header included.

    /** \brief New header received: stamp it now and size data_ for the payload (header copied in). */
    void update_from_header() {
        timestamp_ = TimeSource::now();
        data_.resize(header_.payloadSize + sizeof(header_));
        *reinterpret_cast<OculusMessageHeader*>(data_.data()) = header_;
    }
    /** \brief data_ filled (from a file): copy its first bytes into header_. */
    void update_from_data() {
        header_ = *reinterpret_cast<const OculusMessageHeader*>(data_.data());
    }
    /** \brief Write position of the payload in data_. \return Pointer just after the header. */
    uint8_t* payload_handle() { return data_.data() + sizeof(header_); }

    public:// have to leave constructors public for pybind11

    /** \brief Empty message (zeroed header). */
    Message() { std::memset(&header_, 0, sizeof(header_)); }
    /** \brief Deep copy. \param[in] other Message to copy. */
    Message(const Message& other) :
        timestamp_(other.timestamp_),
        header_(other.header_),
        data_(other.data_)
    {}

    public:

    static Ptr Create()                      { return Ptr(new Message());       }  ///< \return New empty message.
    static Ptr Create(const Message&  other) { return Ptr(new Message(other));  }  ///< \param[in] other Message to copy. \return Deep copy.
    static Ptr Create(const ConstPtr& other) { return Ptr(new Message(*other)); }  ///< \param[in] other Message to copy. \return Deep copy.
    /**
     *  \brief Message from raw bytes.
     *  \param[in] size Number of bytes.
     *  \param[in] data Whole message bytes, header included.
     *  \param[in] stamp Reception stamp.
     *  \return The message, or nullptr if the header is invalid or the size does not match it.
     */
    static Ptr Create(unsigned int size, const uint8_t* data, 
                      const TimePoint& stamp = TimePoint())
    {
        OculusMessageHeader header;
        std::memcpy(&header, data, sizeof(OculusMessageHeader));
        if(!header_valid(header) || size != header.payloadSize + sizeof(OculusMessageHeader)) {
            return nullptr;
        }
        auto res = Create();
        res->header_ = header;
        res->timestamp_ = stamp;
        res->data_.resize(size);
        std::memcpy(res->data_.data(), data, size);
        return res;
    }

    Ptr copy() const { return Create(*this); }  ///< \return Deep copy.
    
    const OculusMessageHeader&  header()    const { return header_;    }  ///< \return Message header.
    const std::vector<uint8_t>& data()      const { return data_;      }  ///< \return Whole message bytes, header included.
    const TimePoint&            timestamp() const { return timestamp_; }  ///< \return Reception stamp (system clock).
    
    // getters below here are merely helpers to read the data.
    uint16_t message_id()      const { return header_.msgId;       }  ///< \return Message type (OculusMessageType).
    uint16_t message_version() const { return header_.msgVersion;  }  ///< \return Message version (2 for V2 pings).
    uint32_t payload_size()    const { return header_.payloadSize; }  ///< \return Payload size [bytes], header excluded.
    
    bool is_ping_message() const { return this->message_id() == messageSimplePingResult; }  ///< \return True for a ping result.
};

/**
 *  \class PingWrapper
 *  \brief Read-only view of a ping result message, independent of its version.
 *
 *  The ping data layout is: result header, nBeams bearings (int16, 0.01 deg), then the image at
 *  ping_data() with nRanges rows of step() bytes (a 4-byte gain first when has_gains()).
 */
class PingWrapper
{
    public:

    using Ptr      = std::shared_ptr<PingWrapper>;        ///< Shared pointer.
    using ConstPtr = std::shared_ptr<const PingWrapper>;  ///< Shared pointer to const.

    using TimeSource = Message::TimeSource;  ///< Clock of the reception stamps.
    using TimePoint  = Message::TimePoint;   ///< Reception stamp.

    protected:

    Message::ConstPtr msg_;  ///< Wrapped message.

    /**
     *  \brief Wrap a message.
     *  \param[in] msg Ping result message.
     *  \throws std::runtime_error if \p msg is null or not a ping result.
     */
    PingWrapper(const Message::ConstPtr& msg) : msg_(msg) {
        if(!msg_) {
            throw std::runtime_error("Trying to make a PingMessage out of empty data.");
        }
        if(!msg_->is_ping_message()) {
            throw std::runtime_error("Trying to make a PingMessage out of non-ping data.");
        }
    }
    
    public:

    Message::ConstPtr           message()   const { return msg_;              }  ///< \return Wrapped message.
    const OculusMessageHeader&  header()    const { return msg_->header();    }  ///< \return Message header.
    const std::vector<uint8_t>& data()      const { return msg_->data();      }  ///< \return Whole message bytes.
    const TimePoint&            timestamp() const { return msg_->timestamp(); }  ///< \return Reception stamp.

    /** \brief Size of one image row. \return (4 if gains) + nBeams * sample size [bytes]. */
    uint32_t step() const {
        return ((this->has_gains() ? 4 : 0) + this->bearing_count()*this->sample_size());
    }

    virtual Ptr copy() const = 0;  ///< \return Deep copy (message included).

    virtual uint16_t       range_count()   const = 0;  ///< \return Number of range rows (nRanges).
    virtual uint16_t       bearing_count() const = 0;  ///< \return Number of beams (nBeams).
    virtual const int16_t* bearing_data()  const = 0;  ///< \return Beam bearings, nBeams values [0.01 deg].
    virtual const uint8_t* ping_data()     const = 0;  ///< \return Start of the image (at imageOffset).
    virtual uint32_t       ping_data_size()     const = 0;  ///< \return Image size [bytes] (imageSize).
    
    virtual bool    has_gains()   const = 0;  ///< \return Each image row starts with a 4-byte gain.
    virtual uint8_t master_mode() const = 0;  ///< \return Frequency mode (1 low, 2 high).
    virtual uint8_t sample_size() const = 0;  ///< \return Bytes per sample (from dataSize, else deduced from the sizes; 0 if inconsistent).
    

    virtual uint32_t ping_index()          const = 0;  ///< \return Ping number (pingId).
    virtual uint32_t ping_firing_date()    const = 0;  ///< \return Ping start time, sonar clock (truncated to an integer for V2).
    virtual double   range()               const = 0;  ///< \return Range [m].
    virtual double   gain_percent()        const = 0;  ///< \return Gain [%].
    virtual double   frequency()           const = 0;  ///< \return Acoustic frequency [Hz].
    virtual double   speed_of_sound_used() const = 0;  ///< \return Speed of sound used [m/s].
    virtual double   range_resolution()    const = 0;  ///< \return Range of one row [m].
    virtual double   temperature()         const = 0;  ///< \return External temperature [deg C].
    virtual double   pressure()            const = 0;  ///< \return External pressure [bar].
    virtual double   heading()             const = 0;  ///< \return Heading [deg] (0 for V1).
    virtual double   roll()                const = 0;  ///< \return Roll [deg] (0 for V1).
    virtual double   pitch()               const = 0;  ///< \return Pitch [deg] (0 for V1).
};

/**
 *  \class PingWrapper1
 *  \brief PingWrapper over a version 1 ping result (OculusSimplePingResult).
 */
class PingWrapper1 : public PingWrapper
{
    public:

    using Ptr      = std::shared_ptr<PingWrapper1>;        ///< Shared pointer.
    using ConstPtr = std::shared_ptr<const PingWrapper1>;  ///< Shared pointer to const.

    protected:

    /**
     *  \brief Wrap a message.
     *  \param[in] msg Ping result message of version other than 2.
     *  \throws std::runtime_error on a null, non-ping or wrong-version message.
     */
    PingWrapper1(const Message::ConstPtr& msg) :
        PingWrapper(msg)
    {
        if(msg->message_version() == 2) {
            throw std::runtime_error(
                "Tried to instanciate a PingWrapper1 with data from a PingWrapper2");
        }
    }

    public:

    static Ptr Create(const Message::ConstPtr& msg) { return Ptr(new PingWrapper1(msg)); }  ///< \param[in] msg Message (see the constructor). \return New wrapper.

    //virtual Ptr copy() const { return Create(this->msg_->copy()); } // not compiling
    virtual PingWrapper::Ptr copy() const { return Create(this->msg_->copy()); }

    /** \brief Ping result header. \return The header at the start of the message. */
    const OculusSimplePingResult& metadata() const {
        return *reinterpret_cast<const OculusSimplePingResult*>(this->msg_->data().data());
    }

    virtual uint16_t       range_count()   const { return this->metadata().nRanges; }
    virtual uint16_t       bearing_count() const { return this->metadata().nBeams;  }
    virtual const int16_t* bearing_data()  const {
        return (const int16_t*)(this->data().data() + sizeof(this->metadata()));
    }
    virtual const uint8_t* ping_data() const {
        return this->data().data() + this->metadata().imageOffset;
    }
    virtual uint32_t ping_data_size() const { return this->metadata().imageSize; }

    virtual bool    has_gains()       const { return this->metadata().fireMessage.flags & 0x4; }
    virtual uint8_t master_mode()     const { return this->metadata().fireMessage.masterMode;  }
    virtual uint8_t sample_size()     const {
        switch(this->metadata().dataSize) {
            case dataSize8Bit:  return 1; break;
            case dataSize16Bit: return 2; break;
            case dataSize24Bit: return 3; break;
            case dataSize32Bit: return 4; break;
            default:
                //invalid value in metadata.dataSize. Deducing from message size.
                auto lineStep = this->metadata().imageSize / this->metadata().nRanges;
                if(lineStep*this->metadata().nRanges != this->metadata().imageSize) {
                    return 0;
                }
                if(this->has_gains())
                    lineStep -= 4;
                auto sampleSize = lineStep / this->metadata().nBeams;
                // Checking integrity
                if(sampleSize*this->metadata().nBeams != lineStep) {
                    return 0;
                }
                return sampleSize;
                break;
        }
    }

    virtual uint32_t ping_index()          const { return this->metadata().pingId;                  }
    virtual uint32_t ping_firing_date()    const { return this->metadata().pingStartTime;           }
    virtual double   range()               const { return this->metadata().fireMessage.range;       }
    virtual double   gain_percent()        const { return this->metadata().fireMessage.gainPercent; } 
    virtual double   frequency()           const { return this->metadata().frequency;               }
    virtual double   speed_of_sound_used() const { return this->metadata().speedOfSoundUsed;        }
    virtual double   range_resolution()    const { return this->metadata().rangeResolution;         }
    virtual double   temperature()         const { return this->metadata().temperature;             }
    virtual double   pressure()            const { return this->metadata().pressure;                }
    virtual double   heading()             const { return 0.0;                                      }
    virtual double   pitch()               const { return 0.0;                                      }
    virtual double   roll()                const { return 0.0;                                      }
};

/**
 *  \class PingWrapper2
 *  \brief PingWrapper over a version 2 ping result (OculusSimplePingResult2).
 */
class PingWrapper2 : public PingWrapper
{
    public:

    using Ptr      = std::shared_ptr<PingWrapper2>;        ///< Shared pointer.
    using ConstPtr = std::shared_ptr<const PingWrapper2>;  ///< Shared pointer to const.

    protected:

    /**
     *  \brief Wrap a message.
     *  \param[in] msg Ping result message of version 2.
     *  \throws std::runtime_error on a null, non-ping or wrong-version message.
     */
    PingWrapper2(const Message::ConstPtr& msg) :
        PingWrapper(msg)
    {
        if(msg->message_version() != 2) {
            throw std::runtime_error(
                "Tried to instanciate a PingWrapper2 with data from a PingWrapper1");
        }
    }

    public:

    static Ptr Create(const Message::ConstPtr& msg) { return Ptr(new PingWrapper2(msg)); }  ///< \param[in] msg Message (see the constructor). \return New wrapper.

    //virtual Ptr copy() const { return Create(this->msg_->copy()); } // not compiling
    virtual PingWrapper::Ptr copy() const { return Create(this->msg_->copy()); }

    /** \brief Ping result header. \return The header at the start of the message. */
    const OculusSimplePingResult2& metadata() const {
        return *reinterpret_cast<const OculusSimplePingResult2*>(this->msg_->data().data());
    }

    virtual uint16_t       range_count()   const { return this->metadata().nRanges; }
    virtual uint16_t       bearing_count() const { return this->metadata().nBeams;  }
    virtual const int16_t* bearing_data()  const {
        return (const int16_t*)(this->data().data() + sizeof(this->metadata()));
    }
    virtual const uint8_t* ping_data() const {
        return this->data().data() + this->metadata().imageOffset;
    }
    virtual uint32_t ping_data_size() const { return this->metadata().imageSize; }

    //virtual bool    has_gains()   const { return this->metadata().fireMessage.flags | 0x4; } // is broken
    virtual bool has_gains() const {
        return this->metadata().imageSize > this->sample_size()*this->bearing_count()*this->range_count();
    }
    virtual uint8_t master_mode() const { return this->metadata().fireMessage.masterMode;  }
    virtual uint8_t sample_size() const {
        switch(this->metadata().dataSize) {
            case dataSize8Bit:  return 1; break;
            case dataSize16Bit: return 2; break;
            case dataSize24Bit: return 3; break;
            case dataSize32Bit: return 4; break;
            default:
                //invalid value in metadata.dataSize. Deducing from message size.
                auto lineStep = this->metadata().imageSize / this->metadata().nRanges;
                if(lineStep*this->metadata().nRanges != this->metadata().imageSize) {
                    return 0;
                }
                if(this->has_gains())
                    lineStep -= 4;
                auto sampleSize = lineStep / this->metadata().nBeams;
                // Checking integrity
                if(sampleSize*this->metadata().nBeams != lineStep) {
                    return 0;
                }
                return sampleSize;
                break;
        }
    }

    virtual uint32_t ping_index()        const { return this->metadata().pingId;                   }
    virtual uint32_t ping_firing_date()  const { return (uint32_t)this->metadata().pingStartTime;  }
    virtual double range()               const { return this->metadata().fireMessage.range;        }
    virtual double gain_percent()        const { return this->metadata().fireMessage.gainPercent;  } 
    virtual double frequency()           const { return this->metadata().frequency;                }
    virtual double speed_of_sound_used() const { return this->metadata().speedOfSoundUsed;         }
    virtual double range_resolution()    const { return this->metadata().rangeResolution;          }
    virtual double temperature()         const { return this->metadata().temperature;              }
    virtual double pressure()            const { return this->metadata().pressure;                 }
    virtual double heading()             const { return this->metadata().heading;                  }
    virtual double pitch()               const { return this->metadata().pitch;                    }
    virtual double roll()                const { return this->metadata().roll;                     }
};

/**
 *  \class PingMessage
 *  \brief Ping result given to the ping callbacks: forwards to the PingWrapper matching the
 *         message version. See PingWrapper for the meaning of each getter.
 */
class PingMessage
{
    public:

    using Ptr      = std::shared_ptr<PingMessage>;        ///< Shared pointer.
    using ConstPtr = std::shared_ptr<const PingMessage>;  ///< Shared pointer to const.

    using TimeSource = Message::TimeSource;  ///< Clock of the reception stamps.
    using TimePoint  = Message::TimePoint;   ///< Reception stamp.

    /**
     *  \brief Wrapper for a message: PingWrapper2 for version 2, else PingWrapper1.
     *  \param[in] msg Message.
     *  \return The wrapper, or nullptr if \p msg is null or not a ping result.
     */
    static PingWrapper::Ptr make_ping_wrapper(const Message::ConstPtr& msg) {
        if(!msg || !msg->is_ping_message()) {
            return nullptr;
        }
        if(msg->message_version() == 2) {
            return PingWrapper2::Create(msg);
        }
        else {
            return PingWrapper1::Create(msg);
        }
    }

    protected:

    PingWrapper::ConstPtr pingData_;  ///< Version-specific view of the message.

    public: // for pybind11

    /**
     *  \brief Wrap a message (public for pybind11; prefer Create()).
     *  \param[in] msg Ping result message.
     */
    PingMessage(const Message::ConstPtr& msg) :
        pingData_(make_ping_wrapper(msg))
    {}

    public:

    static Ptr Create(const Message::ConstPtr& msg) { return Ptr(new PingMessage(msg)); }  ///< \param[in] msg Ping result message. \return New ping.
    /**
     *  \brief Ping from raw bytes.
     *  \param[in] size Number of bytes.
     *  \param[in] data Whole message bytes, header included.
     *  \param[in] stamp Reception stamp.
     *  \return The ping, or nullptr if the bytes are not a valid ping result of that size.
     */
    static Ptr Create(unsigned int size, const uint8_t* data, 
                      const TimePoint& stamp = TimePoint())
    {
        OculusMessageHeader header;
        std::memcpy(&header, data, sizeof(OculusMessageHeader));
        if(!is_ping_message(header) || size != header.payloadSize + sizeof(OculusMessageHeader)) {
            return nullptr;
        }
        return Create(Message::Create(size, data, stamp));
    }

    Message::ConstPtr           message()   const { return pingData_->message();   }  ///< \return Wrapped message.
    const OculusMessageHeader&  header()    const { return pingData_->header();    }  ///< \return Message header.
    const std::vector<uint8_t>& data()      const { return pingData_->data();      }  ///< \return Whole message bytes.
    const TimePoint&            timestamp() const { return pingData_->timestamp(); }  ///< \return Reception stamp (system clock).
    
    uint16_t       range_count()    const { return pingData_->range_count();   }  ///< \return Number of range rows.
    uint16_t       bearing_count()  const { return pingData_->bearing_count(); }  ///< \return Number of beams.
    const int16_t* bearing_data()   const { return pingData_->bearing_data();  }  ///< \return Beam bearings [0.01 deg].
    const uint8_t* ping_data()      const { return pingData_->ping_data();     }  ///< \return Start of the image.
    uint32_t       step()           const { return pingData_->step();          }  ///< \return Size of one image row [bytes].
    uint32_t       ping_data_size() const { return pingData_->ping_data_size();}  ///< \return Image size [bytes].
    /** \brief Offset of the bearings in data(). \return Offset [bytes]. */
    uint32_t bearing_data_offset() const {
        return ((const uint8_t*)this->bearing_data()) - this->data().data();
    }
    /** \brief Offset of the image in data(). \return Offset [bytes]. */
    uint32_t ping_data_offset() const {
        return this->ping_data() - this->data().data();
    }
    
    bool    has_gains()   const { return pingData_->has_gains();   }  ///< \return Each image row starts with a 4-byte gain.
    uint8_t master_mode() const { return pingData_->master_mode(); }  ///< \return Frequency mode (1 low, 2 high).
    uint8_t sample_size() const { return pingData_->sample_size(); }  ///< \return Bytes per sample.

    uint32_t ping_index()          const { return pingData_->ping_index();          }  ///< \return Ping number.
    uint32_t ping_firing_date()    const { return pingData_->ping_firing_date();    }  ///< \return Ping start time (sonar clock, integer).
    double   range()               const { return pingData_->range();               }  ///< \return Range [m].
    double   gain_percent()        const { return pingData_->gain_percent();        }  ///< \return Gain [%].
    double   frequency()           const { return pingData_->frequency();           }  ///< \return Acoustic frequency [Hz].
    double   speed_of_sound_used() const { return pingData_->speed_of_sound_used(); }  ///< \return Speed of sound used [m/s].
    double   range_resolution()    const { return pingData_->range_resolution();    }  ///< \return Range of one row [m].
    double   temperature()         const { return pingData_->temperature();         }  ///< \return External temperature [deg C].
    double   pressure()            const { return pingData_->pressure();            }  ///< \return External pressure [bar].
    double   heading()             const { return pingData_->heading();             }  ///< \return Heading [deg].
    double   roll()                const { return pingData_->roll();                }  ///< \return Roll [deg].
    double   pitch()               const { return pingData_->pitch();               }  ///< \return Pitch [deg].
};


} //namespace oculus

#endif //_DEF_OCULUS_DRIVER_OCULUS_MESSAGE_H_
