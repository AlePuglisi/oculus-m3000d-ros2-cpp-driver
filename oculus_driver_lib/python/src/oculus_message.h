/**
 *  \file oculus_message.h
 *  \brief Declaration of the message bindings initialisation.
 *
 *  \author ENSTA Bretagne Robotics, Pierre Narvor (original oculus_driver library,
 *          https://github.com/ENSTABretagneRobotics/oculus_driver); adapted for the M3000d and the
 *          Barreleye payload by Alessandro Puglisi (2026)
 *
 *  \copyright GNU General Public License v3 or later, as the rest of the oculus_driver library
 *             (Copyright (C) 2020 ENSTA-Bretagne); this file carries no notice of its own.
 */

#ifndef _DEF_OCULUS_PYTHON_OCULUS_MESSAGE_H_
#define _DEF_OCULUS_PYTHON_OCULUS_MESSAGE_H_

// Binds OculusMessage and PingMessage (documented in oculus_message.cpp).
void init_oculus_message(py::module& m);

#endif //_DEF_OCULUS_PYTHON_OCULUS_FILES_H_
