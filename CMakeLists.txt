cmake_minimum_required(VERSION 3.16)
project(5GNR_PHY_Chain VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Optimization flags for PHY performance
set(CMAKE_CXX_FLAGS_RELEASE "-O3 -march=native -ffast-math -DNDEBUG")
set(CMAKE_CXX_FLAGS_DEBUG "-O0 -g -Wall -Wextra -Wpedantic -fsanitize=address")

# Core library
add_library(phy_chain STATIC
    src/ldpc.cpp
    src/rate_match.cpp
    src/harq.cpp
)

target_include_directories(phy_chain PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# Link math library for AWGN noise generation
target_link_libraries(phy_chain PUBLIC m)

# BLER test executable
add_executable(test_bler tests/test_bler.cpp)
target_link_libraries(test_bler PRIVATE phy_chain)

# Unit tests
enable_testing()

add_executable(unit_tests tests/unit_tests.cpp)
target_link_libraries(unit_tests PRIVATE phy_chain)

add_test(NAME UnitTests COMMAND unit_tests)
add_test(NAME BLERTest_MCS5_SNR0 COMMAND test_bler --mcs 5 --snr 0.0 --frames 10)

# Valgrind test
find_program(VALGRIND_EXEC valgrind)
if(VALGRIND_EXEC)
    add_test(NAME ValgrindCheck 
        COMMAND ${VALGRIND_EXEC} --leak-check=full --error-exitcode=1 
        $<TARGET_FILE:unit_tests>)
endif()
