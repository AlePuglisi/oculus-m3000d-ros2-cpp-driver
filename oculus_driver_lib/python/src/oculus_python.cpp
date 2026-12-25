/**
 *  \file oculus_python.cpp
 *  \brief pybind11 module \c _oculus_python: Python bindings of the protocol structures and of the sonar driver.
 *
 *  Exposes the protocol structures, \c OculusSonar (OculusPythonHandle: driver, callbacks and
 *  recorder), the messages (oculus_message.cpp) and the \c files submodule (oculus_files.cpp).
 *  Used from Python through the \c oculus_python package.
 *
 *  \author ENSTA Bretagne Robotics, Pierre Narvor (original oculus_driver library,
 *          https://github.com/ENSTABretagneRobotics/oculus_driver); adapted for the M3000d and the
 *          Barreleye payload by Alessandro Puglisi (2026)
 *
 *  \copyright GNU General Public License v3 or later, as the rest of the oculus_driver library
 *             (Copyright (C) 2020 ENSTA-Bretagne); this file carries no notice of its own.
 */

#include <pybind11/pybind11.h>
namespace py = pybind11;

#include <oculus_driver/Oculus.h>
#include <oculus_driver/OculusMessage.h>
#include <oculus_driver/AsyncService.h>
#include <oculus_driver/SonarDriver.h>
#include <oculus_driver/Recorder.h>

#include "oculus_message.h"
#include "oculus_files.h"

/**
 *  \brief Call a Python message callback from the driver thread, holding the GIL.
 *  \param[in] callback Python callable.
 *  \param[in] msg Message.
 */
inline void message_callback_wrapper(py::object callback, const oculus::Message::ConstPtr& msg)
{
    PyGILState_STATE gstate;
    gstate = PyGILState_Ensure();
    
    callback(py::cast(msg));

    PyGILState_Release(gstate);
}

/**
 *  \brief Call a Python ping callback from the driver thread, holding the GIL.
 *  \param[in] callback Python callable.
 *  \param[in] msg Ping.
 */
inline void ping_callback_wrapper(py::object callback, 
                                  const oculus::PingMessage::ConstPtr& msg)
{
    PyGILState_STATE gstate;
    gstate = PyGILState_Ensure();
    
    callback(py::cast(msg));
    
    PyGILState_Release(gstate);
}

/**
 *  \brief Call a Python status callback from the driver thread, holding the GIL.
 *  \param[in] callback Python callable.
 *  \param[in] status Status message.
 */
inline void status_callback_wrapper(py::object callback, 
                                    const OculusStatusMsg& status)
{
    PyGILState_STATE gstate;
    gstate = PyGILState_Ensure();
    
    callback(py::cast(&status));
    
    PyGILState_Release(gstate);
}

/**
 *  \brief Call a Python configuration callback from the driver thread, holding the GIL.
 *  \param[in] callback Python callable, called with (previous, new).
 *  \param[in] lastConfig Previous configuration.
 *  \param[in] newConfig New configuration.
 */
inline void config_callback_wrapper(py::object callback, 
                                    const OculusSimpleFireMessage& lastConfig,
                                    const OculusSimpleFireMessage& newConfig)
{
    PyGILState_STATE gstate;
    gstate = PyGILState_Ensure();
    
    callback(py::cast(&lastConfig), py::cast(&newConfig));
    
    PyGILState_Release(gstate);
}

/**
 *  \brief Sonar handle exposed to Python as \c OculusSonar: I/O thread, driver and recorder.
 */
struct OculusPythonHandle
{
    oculus::AsyncService service_;   ///< Thread running the network I/O.
    oculus::SonarDriver  sonar_;     ///< Sonar driver.
    oculus::Recorder     recorder_;  ///< .oculus file recorder.
    int recorderCallbackId_;         ///< Id of the recorder message callback (-1 before recording).

    /** \brief Create the driver (not started). */
    OculusPythonHandle() :
        sonar_(service_.io_service()),
        recorderCallbackId_(-1)
    {}
    ~OculusPythonHandle() { this->stop(); }  ///< Stop the I/O thread.

    void start() { service_.start(); }  ///< Start the I/O thread (connects to the sonar).
    void stop()  { service_.stop();  }  ///< Stop the I/O thread.

    /**
     *  \brief Send a fire configuration (SonarDriver::send_ping_config()).
     *  \param[in] obj OculusSimpleFireMessage.
     *  \return True if sent.
     */
    bool send_config(py::object obj) {
        return sonar_.send_ping_config(*obj.cast<const OculusSimpleFireMessage*>());
    }

    /** \brief Last known configuration (SonarDriver::last_ping_config()). \return OculusSimpleFireMessage. */
    py::object current_config() const {
        return py::cast(sonar_.last_ping_config());
    }

    /**
     *  \brief Send a configuration and wait for its confirmation (SonarDriver::request_ping_config()).
     *  \param[in] obj OculusSimpleFireMessage.
     *  \return Configuration reported by the sonar (header msgId 0 if not confirmed).
     */
    py::object request_config(py::object obj) {
        return py::cast(sonar_.request_ping_config(*obj.cast<const OculusSimpleFireMessage*>()));
    }

    /** \brief Add a Python callback called on every message. \param[in] obj Callable(OculusMessage). */
    void add_message_callback(py::object obj) {
        sonar_.add_message_callback(std::bind(message_callback_wrapper, obj,
                                              std::placeholders::_1));
    }
    /** \brief Add a Python callback called on every ping. \param[in] obj Callable(PingMessage). */
    void add_ping_callback(py::object obj) {
        sonar_.add_ping_callback(std::bind(ping_callback_wrapper, obj,
                                           std::placeholders::_1));
    }
    /** \brief Add a Python callback called on every status. \param[in] obj Callable(OculusStatusMsg). */
    void add_status_callback(py::object obj) {
        sonar_.add_status_callback(std::bind(status_callback_wrapper, obj,
                                             std::placeholders::_1));
    }
    /** \brief Add a Python callback called on configuration changes. \param[in] obj Callable(previous, new). */
    void add_config_callback(py::object obj) {
        sonar_.add_config_callback(std::bind(config_callback_wrapper, obj,
                                             std::placeholders::_1,
                                             std::placeholders::_2));
    }

    /**
     *  \brief Start recording every message to a .oculus file (no-op if already recording).
     *  \param[in] filename Output file.
     *  \param[in] overwrite Passed to Recorder::open() (not used there).
     */
    void recorder_start(const std::string& filename, bool overwrite) {
        if(recorder_.is_open()) {
            return;
        }
        recorder_.open(filename, overwrite);
        recorderCallbackId_ = sonar_.add_message_callback(
            std::bind(&OculusPythonHandle::recorder_callback, this,
                      std::placeholders::_1));
    }
    /**
     *  \brief Close the file and remove the recorder callback.
     *  \note A callback id of 0 (the first message callback) is never removed; it then writes
     *        nothing because the file is closed.
     */
    void recorder_stop() {
        recorder_.close();
        if(recorderCallbackId_ > 0) {
            sonar_.remove_message_callback(recorderCallbackId_);
        }
    }
    /** \brief Write one message to the file. \param[in] msg Message. */
    void recorder_callback(const oculus::Message::ConstPtr& msg) const {
        recorder_.write(msg);
    }
    /** \brief Recorder state. \return True if a file is open. */
    bool is_recording() const {
        return recorder_.is_open();
    }
};

/** \brief Module definition: binds the protocol structures, \c OculusSonar, the messages and the \c files submodule. */
PYBIND11_MODULE(_oculus_python, m_)
{
    py::class_<OculusMessageHeader>(m_, "OculusMessageHeader")
        .def(py::init<>())
        .def_readwrite("oculusId",    &OculusMessageHeader::oculusId)
        .def_readwrite("srcDeviceId", &OculusMessageHeader::srcDeviceId)
        .def_readwrite("dstDeviceId", &OculusMessageHeader::dstDeviceId)
        .def_readwrite("msgId",       &OculusMessageHeader::msgId)
        .def_readwrite("msgVersion",  &OculusMessageHeader::msgVersion)
        .def_readwrite("payloadSize", &OculusMessageHeader::payloadSize)
        .def_readwrite("partNumber",      &OculusMessageHeader::partNumber)
        .def("__str__", [](const OculusMessageHeader& header) {
            std::ostringstream oss;
            oss << header;
            return oss.str();
        });

    py::class_<OculusSimpleFireMessage>(m_, "OculusSimpleFireMessage")
        .def(py::init<>())
        .def_readwrite("head",            &OculusSimpleFireMessage::head)
        .def_readwrite("masterMode",      &OculusSimpleFireMessage::masterMode)
        .def_readwrite("pingRate",        &OculusSimpleFireMessage::pingRate)
        .def_readwrite("networkSpeed",    &OculusSimpleFireMessage::networkSpeed)
        .def_readwrite("gammaCorrection", &OculusSimpleFireMessage::gammaCorrection)
        .def_readwrite("flags",           &OculusSimpleFireMessage::flags)
        .def_readwrite("range",           &OculusSimpleFireMessage::range)
        .def_readwrite("gainPercent",     &OculusSimpleFireMessage::gainPercent)
        .def_readwrite("speedOfSound",    &OculusSimpleFireMessage::speedOfSound)
        .def_readwrite("salinity",        &OculusSimpleFireMessage::salinity)
        .def("__str__", [](const OculusSimpleFireMessage& msg) {
            std::ostringstream oss;
            oss << msg;
            return oss.str();
        });

    py::class_<OculusSimplePingResult>(m_, "OculusSimplePingResult")
        .def(py::init<>())
        .def_readonly("fireMessage",       &OculusSimplePingResult::fireMessage)
        .def_readonly("pingId",            &OculusSimplePingResult::pingId)
        .def_readonly("status",            &OculusSimplePingResult::status)
        .def_readonly("frequency",         &OculusSimplePingResult::frequency)
        .def_readonly("temperature",       &OculusSimplePingResult::temperature)
        .def_readonly("pressure",          &OculusSimplePingResult::pressure)
        .def_readonly("speedOfSoundUsed", &OculusSimplePingResult::speedOfSoundUsed)
        .def_readonly("pingStartTime",     &OculusSimplePingResult::pingStartTime)
        .def_readonly("dataSize",          &OculusSimplePingResult::dataSize)
        .def_readonly("rangeResolution",   &OculusSimplePingResult::rangeResolution)
        .def_readonly("nRanges",           &OculusSimplePingResult::nRanges)
        .def_readonly("nBeams",            &OculusSimplePingResult::nBeams)
        .def_readonly("imageOffset",       &OculusSimplePingResult::imageOffset)
        .def_readonly("imageSize",         &OculusSimplePingResult::imageSize)
        .def_readonly("messageSize",       &OculusSimplePingResult::messageSize)
        .def("__str__", [](const OculusSimplePingResult& msg) {
            std::ostringstream oss;
            oss << msg;
            return oss.str();
        });

    py::class_<OculusSimpleFireMessage2>(m_, "OculusSimpleFireMessage2")
        .def(py::init<>())
        .def_readwrite("head",            &OculusSimpleFireMessage2::head)
        .def_readwrite("masterMode",      &OculusSimpleFireMessage2::masterMode)
        .def_readwrite("pingRate",        &OculusSimpleFireMessage2::pingRate)
        .def_readwrite("networkSpeed",    &OculusSimpleFireMessage2::networkSpeed)
        .def_readwrite("gammaCorrection", &OculusSimpleFireMessage2::gammaCorrection)
        .def_readwrite("flags",           &OculusSimpleFireMessage2::flags)
        .def_readwrite("range",           &OculusSimpleFireMessage2::range)
        .def_readwrite("gainPercent",     &OculusSimpleFireMessage2::gainPercent)
        .def_readwrite("speedOfSound",    &OculusSimpleFireMessage2::speedOfSound)
        .def_readwrite("salinity",        &OculusSimpleFireMessage2::salinity)
        .def_readwrite("extFlags",        &OculusSimpleFireMessage2::extFlags)
        .def("__str__", [](const OculusSimpleFireMessage2& msg) {
            std::ostringstream oss;
            oss << msg;
            return oss.str();
        });

    py::class_<OculusSimplePingResult2>(m_, "OculusSimplePingResult2")
        .def(py::init<>())
        .def_readonly("fireMessage",       &OculusSimplePingResult2::fireMessage)
        .def_readonly("pingId",            &OculusSimplePingResult2::pingId)
        .def_readonly("status",            &OculusSimplePingResult2::status)
        .def_readonly("frequency",         &OculusSimplePingResult2::frequency)
        .def_readonly("temperature",       &OculusSimplePingResult2::temperature)
        .def_readonly("pressure",          &OculusSimplePingResult2::pressure)
        .def_readonly("heading",           &OculusSimplePingResult2::heading)
        .def_readonly("pitch",             &OculusSimplePingResult2::pitch)
        .def_readonly("roll",              &OculusSimplePingResult2::roll)
        .def_readonly("speedOfSoundUsed", &OculusSimplePingResult2::speedOfSoundUsed)
        .def_readonly("pingStartTime",     &OculusSimplePingResult2::pingStartTime)
        .def_readonly("dataSize",          &OculusSimplePingResult2::dataSize)
        .def_readonly("rangeResolution",   &OculusSimplePingResult2::rangeResolution)
        .def_readonly("nRanges",           &OculusSimplePingResult2::nRanges)
        .def_readonly("nBeams",            &OculusSimplePingResult2::nBeams)
        .def_readonly("spare0",            &OculusSimplePingResult2::spare0)
        .def_readonly("spare1",            &OculusSimplePingResult2::spare1)
        .def_readonly("spare2",            &OculusSimplePingResult2::spare2)
        .def_readonly("spare3",            &OculusSimplePingResult2::spare3)
        .def_readonly("imageOffset",       &OculusSimplePingResult2::imageOffset)
        .def_readonly("imageSize",         &OculusSimplePingResult2::imageSize)
        .def_readonly("messageSize",       &OculusSimplePingResult2::messageSize)
        .def("__str__", [](const OculusSimplePingResult2& msg) {
            std::ostringstream oss;
            oss << msg;
            return oss.str();
        });


    py::class_<OculusVersionInfo>(m_, "OculusVersionInfo")
        .def(py::init<>())
        .def_readonly("firmwareVersion0", &OculusVersionInfo::firmwareVersion0)
        .def_readonly("firmwareDate0",    &OculusVersionInfo::firmwareDate0)
        .def_readonly("firmwareVersion1", &OculusVersionInfo::firmwareVersion1)
        .def_readonly("firmwareDate1",    &OculusVersionInfo::firmwareDate1)
        .def_readonly("firmwareVersion2", &OculusVersionInfo::firmwareVersion2)
        .def_readonly("firmwareDate2",    &OculusVersionInfo::firmwareDate2);
        //.def("__str__", [](const OculusVersionInfo& version) {
        //    std::ostringstream oss;
        //    oss << version;
        //    return oss.str();
        //});

    py::class_<OculusStatusMsg>(m_, "OculusStatusMsg")
        .def(py::init<>())
        .def_readonly("hdr",             &OculusStatusMsg::hdr)
        .def_readonly("deviceId",        &OculusStatusMsg::deviceId)
        .def_readonly("deviceType",      &OculusStatusMsg::deviceType)
        .def_readonly("partNumber",      &OculusStatusMsg::partNumber)
        .def_readonly("status",          &OculusStatusMsg::status)
        .def_readonly("versionInfo",      &OculusStatusMsg::versionInfo)
        .def_readonly("ipAddr",          &OculusStatusMsg::ipAddr)
        .def_readonly("ipMask",          &OculusStatusMsg::ipMask)
        .def_readonly("connectedIpAddr", &OculusStatusMsg::connectedIpAddr)
        .def_readonly("macAddr0",        &OculusStatusMsg::macAddr0)
        .def_readonly("macAddr1",        &OculusStatusMsg::macAddr1)
        .def_readonly("macAddr2",        &OculusStatusMsg::macAddr2)
        .def_readonly("macAddr3",        &OculusStatusMsg::macAddr3)
        .def_readonly("macAddr4",        &OculusStatusMsg::macAddr4)
        .def_readonly("macAddr5",        &OculusStatusMsg::macAddr5)
        .def_readonly("temperature0",    &OculusStatusMsg::temperature0)
        .def_readonly("temperature1",    &OculusStatusMsg::temperature1)
        .def_readonly("temperature2",    &OculusStatusMsg::temperature2)
        .def_readonly("temperature3",    &OculusStatusMsg::temperature3)
        .def_readonly("temperature4",    &OculusStatusMsg::temperature4)
        .def_readonly("temperature5",    &OculusStatusMsg::temperature5)
        .def_readonly("temperature6",    &OculusStatusMsg::temperature6)
        .def_readonly("temperature7",    &OculusStatusMsg::temperature7)
        .def_readonly("pressure",        &OculusStatusMsg::pressure)
        .def("__str__", [](const OculusStatusMsg& msg) {
            std::ostringstream oss;
            oss << msg;
            return oss.str();
        });

    py::class_<OculusPythonHandle>(m_, "OculusSonar")
        .def(py::init<>())
        .def("start",       &OculusPythonHandle::start)
        .def("stop",        &OculusPythonHandle::stop)

        .def("send_config",    &OculusPythonHandle::send_config)
        .def("request_config", &OculusPythonHandle::request_config)
        .def("current_config", &OculusPythonHandle::current_config)

        .def("add_message_callback", &OculusPythonHandle::add_message_callback)
        .def("add_ping_callback",    &OculusPythonHandle::add_ping_callback)
        .def("add_status_callback",  &OculusPythonHandle::add_status_callback)
        .def("add_config_callback",  &OculusPythonHandle::add_config_callback)

        .def("recorder_start", &OculusPythonHandle::recorder_start)
        .def("recorder_stop",  &OculusPythonHandle::recorder_stop)
        .def("is_recording",   &OculusPythonHandle::is_recording);

    init_oculus_message(m_);
    init_oculus_python_files(m_);
}




