cmake_minimum_required(VERSION 3.25)
project(AmphySpeedTree41 LANGUAGES CXX)
if(NOT MSVC OR NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "Use a Windows MSVC x64 generator (-A x64).")
endif()
option(AMPHY_LEGACY_DEBUG_ABI "Build optimized configurations with the legacy /MTd ABI" ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(AMPHY_LEGACY_DEBUG_ABI)
  set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreadedDebug)
else()
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()
set(SDK "${CMAKE_CURRENT_SOURCE_DIR}/Source/SourceCode")
set(SOURCES
  Allocator.cpp BillboardLeaf.cpp Branch.cpp BranchInfo.cpp Camera.cpp
  FileAccess.cpp FrondEngine.cpp IndexedGeometry.cpp LeafGeometry.cpp
  LeafInfo.cpp LeafLod.cpp LightingEngine.cpp MapBank.cpp ProjectedShadow.cpp
  RootSupportInfo.cpp SimpleBillboard.cpp SpeedTreeRT.cpp SpeedWind.cpp
  TreeEngine.cpp TreeInfo.cpp WindEngine.cpp WindInfo.cpp
  LibSpline_Source/IdvSpline.cpp LibRandom_Source/ExtendedReal.cpp
  LibRandom_Source/IdvRandom.cpp LibRandom_Source/RobertDavies_Random.cpp
  LibVector_Source/Region.cpp LibVector_Source/Transform.cpp LibVector_Source/Vec.cpp
  EvalKey_Source/IdvTime.cpp EvalKey_Source/SpeedTreeKeyUtility.cpp)
list(TRANSFORM SOURCES PREPEND "${SDK}/")
add_library(SpeedTreeRT STATIC ${SOURCES})
target_include_directories(SpeedTreeRT PUBLIC "${SDK}")
# Match the original licensed Full Z-up configuration. No change to authorization code.
target_compile_definitions(SpeedTreeRT PRIVATE WIN32 _LIB FULL_SPEEDTREE_LIB UPVECTOR_POS_Z
  AMPHY_MODERN_ALLOCATOR _HAS_STD_BYTE=0 _CRT_SECURE_NO_WARNINGS _SILENCE_ALL_CXX17_DEPRECATION_WARNINGS)
if(AMPHY_LEGACY_DEBUG_ABI)
  target_compile_definitions(SpeedTreeRT PUBLIC _DEBUG _ITERATOR_DEBUG_LEVEL=2)
  # Release defaults contain NDEBUG; the compatibility build retains assertions.
  target_compile_options(SpeedTreeRT PUBLIC /UNDEBUG)
endif()
target_compile_options(SpeedTreeRT PRIVATE /W3 /EHsc /fp:precise /we4311 /we4312 /we4302)
target_link_libraries(SpeedTreeRT PUBLIC advapi32)
set_target_properties(SpeedTreeRT PROPERTIES OUTPUT_NAME SpeedTreeRT)
include(CTest)
if(BUILD_TESTING)
  add_executable(amphy-speedtree-test tools/SpeedTreeTest.cpp)
  target_link_libraries(amphy-speedtree-test PRIVATE SpeedTreeRT)
  add_test(NAME SpeedTreeSplineRegression COMMAND amphy-speedtree-test --spline)
  target_compile_definitions(amphy-speedtree-test PRIVATE AMPHY_MODERN_ALLOCATOR _HAS_STD_BYTE=0)
endif()

# Separate source-compatibility overlay. The native public SDK stays intact.
set(LEGACY_INCLUDE "${CMAKE_CURRENT_BINARY_DIR}/legacy/include")
file(MAKE_DIRECTORY "${LEGACY_INCLUDE}")
configure_file("${SDK}/SpeedTreeRT.h" "${LEGACY_INCLUDE}/SpeedTree41Native.h" COPYONLY)
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/compat/SpeedTreeRT.h" "${LEGACY_INCLUDE}/SpeedTreeRT.h" COPYONLY)
if(BUILD_TESTING)
  add_executable(amphy-speedtree-legacy-test tools/LegacyCompatibilityTest.cpp)
  target_include_directories(amphy-speedtree-legacy-test BEFORE PRIVATE "${LEGACY_INCLUDE}")
  target_link_libraries(amphy-speedtree-legacy-test PRIVATE SpeedTreeRT)
endif()
