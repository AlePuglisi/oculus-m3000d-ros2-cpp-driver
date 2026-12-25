foreach(name core stream)
  add_executable(oculus_test_${name} test_${name}.cpp)
  target_link_libraries(oculus_test_${name} PRIVATE oculus_app_core oculus_simulator_core)
  target_compile_options(oculus_test_${name} PRIVATE -Wall -Wextra)
endforeach()
target_compile_definitions(oculus_test_core PRIVATE DEFAULT_CONFIG="${PROJECT_SOURCE_DIR}/oculus_app/config/oculus_app.yaml")

add_test(NAME core COMMAND oculus_test_core)
# The simulated sonar uses the ports of the real one: these tests run one at a time, and no other
# program connected to a sonar can run meanwhile.
foreach(scenario stream slow broken lost)
  add_test(NAME ${scenario} COMMAND oculus_test_stream ${scenario})
  set_tests_properties(${scenario} PROPERTIES RESOURCE_LOCK sonar_ports TIMEOUT 60)
endforeach()

if(OCULUS_QT)
  add_executable(oculus_test_gui test_gui.cpp)
  target_link_libraries(oculus_test_gui PRIVATE oculus_app_widgets oculus_simulator_core)
  target_compile_options(oculus_test_gui PRIVATE -Wall -Wextra)
  add_test(NAME gui COMMAND oculus_test_gui)
  set_tests_properties(gui PROPERTIES RESOURCE_LOCK sonar_ports TIMEOUT 60)
endif()
