# Reference evaluator built only from the pristine OpenRigLogic snapshot in ThirdParty/OpenRigLogic, independent of
# the engine. RigLogicTest compares the package's evaluation against what this writes.
#
#   cmake -S Tests/ReferenceEvaluator -B <build> -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build <build>
#   <build>/rlref eval <face.dna> Tests/RigLogicTest/Data/face_poses.txt <out>/face_reference.bin 0
cmake_minimum_required(VERSION 3.15)
project(rlref CXX)
set(CMAKE_CXX_STANDARD 17)
set(ORL_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../ThirdParty/OpenRigLogic" CACHE PATH "OpenRigLogic sources (include/ and src/)")
file(GLOB_RECURSE ORL_SOURCES "${ORL_ROOT}/src/*.cpp")
add_library(riglogic_ref STATIC ${ORL_SOURCES})
target_include_directories(riglogic_ref PUBLIC "${ORL_ROOT}/include" PRIVATE "${ORL_ROOT}/src")
target_compile_definitions(riglogic_ref PUBLIC RL_BUILD_WITH_XYZ_ROTATION_ORDER RL_BUILD_WITH_XZY_ROTATION_ORDER RL_BUILD_WITH_YXZ_ROTATION_ORDER RL_BUILD_WITH_YZX_ROTATION_ORDER RL_BUILD_WITH_ZXY_ROTATION_ORDER RL_BUILD_WITH_ZYX_ROTATION_ORDER)
add_executable(rlref rlref.cpp)
target_link_libraries(rlref PRIVATE riglogic_ref)
