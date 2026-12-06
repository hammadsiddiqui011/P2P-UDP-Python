cmake_minimum_required(VERSION 3.16)
project(P2PUdp LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Threads REQUIRED)

# All modules of the peer, built once and shared by every program
add_library(p2p STATIC
    src/common/Json.cpp
    src/common/Sha256.cpp
    src/common/Base64.cpp
    src/common/Console.cpp
    src/net/Address.cpp
    src/net/UdpSocket.cpp
    src/protocol/Protocol.cpp
    src/peer/Config.cpp
    src/peer/Membership.cpp
    src/peer/ChatService.cpp
    src/peer/FileInfo.cpp
    src/peer/FileSharing.cpp
    src/peer/PeerNode.cpp
)
target_link_libraries(p2p PUBLIC Threads::Threads)
if(WIN32)
    target_link_libraries(p2p PUBLIC ws2_32)
endif()
if(MSVC)
    target_compile_options(p2p PRIVATE /W4)
else()
    target_compile_options(p2p PRIVATE -Wall -Wextra)
endif()

# The peer program
add_executable(p2p_peer src/main.cpp)
target_link_libraries(p2p_peer PRIVATE p2p)

# Experiment tools and tests: one program per file
file(GLOB TOOL_SOURCES CONFIGURE_DEPENDS tools/*.cpp)
file(GLOB TEST_SOURCES CONFIGURE_DEPENDS tests/*.cpp)
foreach(source IN LISTS TOOL_SOURCES TEST_SOURCES)
    get_filename_component(name ${source} NAME_WE)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE p2p)
endforeach()

enable_testing()
add_test(NAME protocol_test COMMAND protocol_test)
