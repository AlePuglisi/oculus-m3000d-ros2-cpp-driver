# Built from the CMakeLists.txt in the root of the repository, which also builds oculus_driver_lib.
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(OCULUS_WITH_QT "Build oculus_gui, and the control window of oculus_cv_viewer" ON)
set(OCULUS_QT_VERSION "" CACHE STRING "Qt version, 5 or 6 (empty: chosen automatically)")

find_package(Threads REQUIRED)
find_package(OpenCV 4 REQUIRED COMPONENTS core imgproc imgcodecs videoio highgui)
message(STATUS "OpenCV ${OpenCV_VERSION} (${OpenCV_DIR})")

# --- Qt version ----------------------------------------------------------------------------------
# OpenCV can use Qt for its own windows. One program cannot mix Qt 5 and Qt 6, so the control window
# of oculus_cv_viewer needs the version used by OpenCV.
if(NOT DEFINED OCULUS_OPENCV_QT AND NOT CMAKE_CROSSCOMPILING)
  file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/opencv_info.cpp
    "#include <iostream>\n#include <opencv2/core.hpp>\nint main() { std::cout << cv::getBuildInformation(); }\n")
  try_run(info_run info_compiled ${CMAKE_CURRENT_BINARY_DIR}/opencv_info ${CMAKE_CURRENT_BINARY_DIR}/opencv_info.cpp
    CMAKE_FLAGS "-DINCLUDE_DIRECTORIES=${OpenCV_INCLUDE_DIRS}" LINK_LIBRARIES opencv_core
    RUN_OUTPUT_VARIABLE info)
  set(found "")
  if(info_compiled AND info MATCHES "QT:[ \t]+YES \\(ver ([0-9]+)")
    set(found ${CMAKE_MATCH_1})
  endif()
  set(OCULUS_OPENCV_QT "${found}" CACHE INTERNAL "Qt version used by the OpenCV windows (empty: another toolkit)")
endif()

set(OCULUS_QT "")
if(OCULUS_WITH_QT)
  if(OCULUS_QT_VERSION)
    set(candidates ${OCULUS_QT_VERSION})
  elseif(OCULUS_OPENCV_QT)
    set(candidates ${OCULUS_OPENCV_QT})
  else()
    set(candidates 6 5)
  endif()
  foreach(version IN LISTS candidates)
    find_package(Qt${version} QUIET COMPONENTS Widgets)
    if(Qt${version}_FOUND)
      set(OCULUS_QT ${version})
      break()
    endif()
  endforeach()
  if(NOT OCULUS_QT)
    list(JOIN candidates " or " candidates)
    message(FATAL_ERROR "Qt ${candidates} not found. Install qtbase5-dev (Qt 5) or qt6-base-dev (Qt 6), "
      "or use -DOCULUS_WITH_QT=OFF to build only oculus_cv_viewer with the keyboard controls.")
  endif()
  if(OCULUS_OPENCV_QT AND NOT OCULUS_QT STREQUAL OCULUS_OPENCV_QT)
    message(WARNING "OpenCV uses Qt ${OCULUS_OPENCV_QT} and the application Qt ${OCULUS_QT}: oculus_cv_viewer is "
      "built without the control window. oculus_gui is not affected.")
  endif()
  message(STATUS "Qt ${OCULUS_QT} (OpenCV windows: ${OCULUS_OPENCV_QT})")
endif()

# --- Everything except the windows ---------------------------------------------------------------
add_library(oculus_app_core STATIC
  src/AppConfig.cpp
  src/EventLog.cpp
  src/FileReplay.cpp
  src/ImageProjector.cpp
  src/LiveSonar.cpp
  src/Overlay.cpp
  src/Ping.cpp
  src/Recorder.cpp
  src/SonarSettings.cpp
  src/SonarStream.cpp
  src/StreamStats.cpp
  src/ViewGeometry.cpp
  src/WorkerQueue.cpp
  src/processing/BuiltinSteps.cpp
  src/processing/CustomStep.cpp   # your algorithm; add new files below it
)
target_include_directories(oculus_app_core PUBLIC include)
target_include_directories(oculus_app_core SYSTEM PUBLIC ${OpenCV_INCLUDE_DIRS})
target_link_libraries(oculus_app_core PUBLIC
  oculus_driver opencv_core opencv_imgproc opencv_imgcodecs opencv_videoio Threads::Threads)
target_compile_options(oculus_app_core PRIVATE -Wall -Wextra)

set(OCULUS_PROGRAMS "")

# --- Qt widgets ----------------------------------------------------------------------------------
if(OCULUS_QT)
  add_library(oculus_app_widgets STATIC
    src/gui/ControlPanel.cpp
    src/gui/MainWindow.cpp
    src/gui/SliderRow.cpp
    src/gui/SonarView.cpp
    include/oculus_app/gui/ControlPanel.hpp   # headers with Q_OBJECT
    include/oculus_app/gui/MainWindow.hpp
    include/oculus_app/gui/SonarView.hpp
  )
  set_target_properties(oculus_app_widgets PROPERTIES AUTOMOC ON)
  target_link_libraries(oculus_app_widgets PUBLIC oculus_app_core Qt${OCULUS_QT}::Widgets)
  target_compile_options(oculus_app_widgets PRIVATE -Wall -Wextra)

  add_executable(oculus_gui src/main_gui.cpp)
  target_link_libraries(oculus_gui PRIVATE oculus_app_widgets)
  list(APPEND OCULUS_PROGRAMS oculus_gui)
endif()

# --- OpenCV window: the only program that links opencv_highgui -------------------------------------
add_executable(oculus_cv_viewer src/main_cv_viewer.cpp)
target_link_libraries(oculus_cv_viewer PRIVATE oculus_app_core opencv_highgui)
target_compile_options(oculus_cv_viewer PRIVATE -Wall -Wextra)
if(OCULUS_QT AND (NOT OCULUS_OPENCV_QT OR OCULUS_QT STREQUAL OCULUS_OPENCV_QT))
  set(opencv_qt 0)
  if(OCULUS_OPENCV_QT)
    set(opencv_qt ${OCULUS_OPENCV_QT})
  endif()
  target_compile_definitions(oculus_cv_viewer PRIVATE OCULUS_HAS_CONTROLS OCULUS_OPENCV_QT_VERSION=${opencv_qt})
  target_link_libraries(oculus_cv_viewer PRIVATE oculus_app_widgets)
endif()
list(APPEND OCULUS_PROGRAMS oculus_cv_viewer)

# --- Simulated sonar -----------------------------------------------------------------------------
add_library(oculus_simulator_core STATIC tools/SonarSimulator.cpp)
target_include_directories(oculus_simulator_core PUBLIC tools)
target_link_libraries(oculus_simulator_core PUBLIC oculus_driver Threads::Threads)
target_compile_options(oculus_simulator_core PRIVATE -Wall -Wextra)
add_executable(oculus_simulator tools/oculus_simulator.cpp)
target_link_libraries(oculus_simulator PRIVATE oculus_simulator_core)
list(APPEND OCULUS_PROGRAMS oculus_simulator)

# --- Tests ---------------------------------------------------------------------------------------
if(BUILD_TESTING)
  add_subdirectory(tests)
endif()

# --- Installation (optional: the programs also run from the build folder) --------------------------
# The library goes in its own folder, not to replace the one used by the ROS2 driver.
include(GNUInstallDirs)
set_target_properties(${OCULUS_PROGRAMS} PROPERTIES INSTALL_RPATH "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}/oculus_app")
install(TARGETS ${OCULUS_PROGRAMS} RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(TARGETS oculus_driver LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/oculus_app)
install(FILES config/oculus_app.yaml DESTINATION ${CMAKE_INSTALL_DATADIR}/oculus_app)
