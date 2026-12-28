include(GoogleTest)

add_executable(ja2_tests TranslationTables.cpp LanguageSelection.cpp)
target_include_directories(ja2_tests PRIVATE
  "${CMAKE_SOURCE_DIR}/i18n"
  "${CMAKE_SOURCE_DIR}/i18n/include"
  "${CMAKE_SOURCE_DIR}/sgp"
  "${CMAKE_SOURCE_DIR}/ext/VFS/include")
target_sources(ja2_tests PRIVATE "${CMAKE_SOURCE_DIR}/i18n/language.cpp")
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
  BufferLoad.cpp
  CoreCompression.cpp
  CoreLogic.cpp
  KeyMap.cpp
  KeyMapStringToEnumStub.cpp
  LineDraw.cpp
  PhysMath.cpp
  PopupBoxLayout.cpp
  QuantizePalette.cpp
  Rng.cpp
  ShadeMath.cpp
  TileCache.cpp
  VfsIniParser.cpp
  VfsStringTools.cpp
  WordWrapLayout.cpp
  core_stubs.cpp
  # Pure palette-shading primitives extracted from sgp/shading.cpp so the
  # render's shade/brighten math is unit-testable without DirectDraw.
  "${CMAKE_SOURCE_DIR}/sgp/shade math.cpp"
  "${CMAKE_SOURCE_DIR}/sgp/Random.cpp"
  "${CMAKE_SOURCE_DIR}/sgp/Compression.cpp"
  "${CMAKE_SOURCE_DIR}/sgp/BufferMan.cpp"
  "${CMAKE_SOURCE_DIR}/sgp/line.cpp"
  "${CMAKE_SOURCE_DIR}/sgp/stringicmp.cpp"
  # LRU tile cache under test; TileCache.cpp supplies the only stubs needed
  # (file enumeration, tile-surface + structure loading), no DirectDraw.
  "${CMAKE_SOURCE_DIR}/TileEngine/Tile Cache.cpp"
  "${CMAKE_SOURCE_DIR}/TileEngine/phys math.cpp"
  "${CMAKE_SOURCE_DIR}/Utils/KeyMap.cpp"
  # Popup box UI layer under test; PopupBoxLayout.cpp supplies the video/font
  # stubs so box geometry and screen clamping run headless.
  "${CMAKE_SOURCE_DIR}/Utils/PopUpBox.cpp"
  # UI text layout under test; WordWrapLayout.cpp supplies deterministic
  # font-metric stubs so no GDI/DirectX runtime is needed.
  "${CMAKE_SOURCE_DIR}/Utils/WordWrap.cpp"
  # Color quantization (octree) + palette mapping; pure algorithms.
  "${CMAKE_SOURCE_DIR}/Utils/Quantize.cpp"
  "${CMAKE_SOURCE_DIR}/Utils/Quantize Wrap.cpp")
target_include_directories(ja2_core_tests PRIVATE
  "${CMAKE_SOURCE_DIR}/sgp"
  "${CMAKE_SOURCE_DIR}/Utils"
  "${CMAKE_SOURCE_DIR}/Ja2"
  "${CMAKE_SOURCE_DIR}/TileEngine"
  "${CMAKE_SOURCE_DIR}/Laptop"
  "${CMAKE_SOURCE_DIR}/ext/VFS/include"
  "${CMAKE_SOURCE_DIR}/i18n/include")
# bfVFS supplies the ini parsing units under test ( vfs_parser_tools.cpp,
# vfs_property_container.cpp, String/File plumbing ); the tests use only
# in-RAM CBufferFile, so no VFS global initialization is required.
target_link_libraries(ja2_core_tests PRIVATE gtest_main zlib bfVFS)
set_target_properties(ja2_core_tests PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
gtest_discover_tests(ja2_core_tests DISCOVERY_MODE PRE_TEST)
