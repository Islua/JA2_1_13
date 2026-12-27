include(GoogleTest)

add_executable(ja2_tests TranslationTables.cpp)
target_include_directories(ja2_tests PRIVATE "${CMAKE_SOURCE_DIR}/i18n")
target_link_libraries(ja2_tests PRIVATE gtest_main)
# not beside the game executables: CMAKE_RUNTIME_OUTPUT_DIRECTORY may be a game
# directory, and CI packages every build/*.exe
set_target_properties(ja2_tests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
gtest_discover_tests(ja2_tests DISCOVERY_MODE PRE_TEST)

# Core-game unit tests: first-party engine units compiled headless.
# core_stubs.cpp supplies the minimal sgp runtime symbols (allocator, assert
# handler) these units reference; Compression.cpp is compiled here exactly as
# the sgp library compiles it (same headers, same zlib).
add_executable(ja2_core_tests
  CoreCompression.cpp
  CoreLogic.cpp
  KeyMap.cpp
  KeyMapStringToEnumStub.cpp
  PhysMath.cpp
  Rng.cpp
  core_stubs.cpp
  "${CMAKE_SOURCE_DIR}/sgp/Random.cpp"
  "${CMAKE_SOURCE_DIR}/sgp/Compression.cpp"
  "${CMAKE_SOURCE_DIR}/sgp/line.cpp"
  "${CMAKE_SOURCE_DIR}/sgp/stringicmp.cpp"
  "${CMAKE_SOURCE_DIR}/TileEngine/phys math.cpp"
  "${CMAKE_SOURCE_DIR}/Utils/KeyMap.cpp")
target_include_directories(ja2_core_tests PRIVATE
  "${CMAKE_SOURCE_DIR}/sgp"
  "${CMAKE_SOURCE_DIR}/Utils"
  "${CMAKE_SOURCE_DIR}/Ja2"
  "${CMAKE_SOURCE_DIR}/TileEngine"
  "${CMAKE_SOURCE_DIR}/ext/VFS/include"
  "${CMAKE_SOURCE_DIR}/i18n/include")
target_link_libraries(ja2_core_tests PRIVATE gtest_main zlib)
set_target_properties(ja2_core_tests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
gtest_discover_tests(ja2_core_tests DISCOVERY_MODE PRE_TEST)
