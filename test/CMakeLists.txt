# Tests for vscpl2drv-btdetect (Linux and macOS).
#
# test-presence checks matching, timeouts and the event templates.
# test-driver loads the built driver with dlopen and runs it with the
# simulated scanner: no Bluetooth hardware is needed.

if(WIN32)
    return()
endif()

add_executable(test-presence test-presence.cpp ${CMAKE_SOURCE_DIR}/src/presence.cpp)
target_include_directories(test-presence PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${VSCP_NLOHMANN_INCLUDE_DIR})
add_test(NAME presence COMMAND test-presence)

add_executable(test-driver test-driver.cpp)
target_include_directories(test-driver PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${VSCP_ROOT}/src/vscp/common
    ${VSCP_ROOT}/src/common)
target_link_libraries(test-driver PRIVATE Threads::Threads ${CMAKE_DL_LIBS})
add_dependencies(test-driver vscpl2drv-btdetect)

add_test(NAME driver COMMAND test-driver $<TARGET_FILE:vscpl2drv-btdetect>)
set_tests_properties(driver PROPERTIES TIMEOUT 120)
