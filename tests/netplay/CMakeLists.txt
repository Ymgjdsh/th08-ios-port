cmake_minimum_required(VERSION 3.20)
project(th08_netplay_protocol_tests LANGUAGES CXX)

add_executable(th08-netplay-protocol-tests
    MultiNetProtocolTests.cpp
    ../../src/modern/netplay/MultiNetFrameSync.cpp
    ../../src/modern/netplay/MultiNetProtocol.cpp)
target_include_directories(th08-netplay-protocol-tests PRIVATE ../../src)
target_compile_features(th08-netplay-protocol-tests PRIVATE cxx_std_98)
enable_testing()
add_test(NAME th08-netplay-protocol COMMAND th08-netplay-protocol-tests)

add_executable(th08-netplay-session-tests
    MultiNetSessionTests.cpp
    ../../src/modern/netplay/MultiNetFrameSync.cpp
    ../../src/modern/netplay/MultiNetProtocol.cpp
    ../../src/modern/netplay/MultiNetSession.cpp)
target_include_directories(th08-netplay-session-tests PRIVATE ../../src)
target_compile_features(th08-netplay-session-tests PRIVATE cxx_std_98)
if(WIN32)
    target_link_libraries(th08-netplay-session-tests PRIVATE ws2_32)
endif()
add_test(NAME th08-netplay-session COMMAND th08-netplay-session-tests)
