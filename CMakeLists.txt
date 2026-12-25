# C++ application for the Oculus sonars, without ROS.
#   cmake -S . -B build && cmake --build build -j4
cmake_minimum_required(VERSION 3.16)
project(oculus_app VERSION 1.0.0 LANGUAGES CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

if(POLICY CMP0146)
  cmake_policy(SET CMP0146 OLD)  # silences a warning of the OpenCV versions built with CUDA
endif()

include(CTest)  # BUILD_TESTING option, ON by default

# The library is built here, so that the application never uses an older one installed in /usr/local.
# EXCLUDE_FROM_ALL also leaves out its install rules (see oculus_app/CMakeLists.txt).
add_subdirectory(oculus_driver_lib EXCLUDE_FROM_ALL)
# Its headers are not checked for warnings in the application
get_target_property(driver_includes oculus_driver INTERFACE_INCLUDE_DIRECTORIES)
set_target_properties(oculus_driver PROPERTIES INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "${driver_includes}")
add_subdirectory(oculus_app)
