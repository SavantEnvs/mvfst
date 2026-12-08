# Fuzz build for mvfst (mayhem/ only). Pulls upstream's own CMake tree in as a subproject
# (EXCLUDE_FROM_ALL: only the libraries the harnesses link get built) and compiles all of it with
# the sanitizer + SanCov flags build.sh passes in CMAKE_CXX_FLAGS.
cmake_minimum_required(VERSION 3.16)
project(mvfst_mayhem_fuzz C CXX)

set(MVFST_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../..")
add_subdirectory("${MVFST_ROOT}" mvfst EXCLUDE_FROM_ALL)

set(LIB_FUZZING_ENGINE "-fsanitize=fuzzer" CACHE STRING "libFuzzer link flag")
set(STANDALONE_FUZZ_MAIN "" CACHE FILEPATH "run-once driver (C)")

set(MAYHEM_LSAN_OFF "${CMAKE_CURRENT_SOURCE_DIR}/../lsan_off.cc" CACHE FILEPATH "LSan-off TU")
add_library(mayhem_lsan_off OBJECT "${MAYHEM_LSAN_OFF}")
add_library(mayhem_standalone_main OBJECT "${STANDALONE_FUZZ_MAIN}")
set_source_files_properties("${STANDALONE_FUZZ_MAIN}" PROPERTIES LANGUAGE C)

function(mayhem_fuzzer name)
  set(src "${CMAKE_CURRENT_SOURCE_DIR}/../harnesses/${name}.cpp")
  add_executable(${name} "${src}" $<TARGET_OBJECTS:mayhem_lsan_off>)
  target_link_libraries(${name} PRIVATE ${ARGN})
  target_link_options(${name} PRIVATE ${LIB_FUZZING_ENGINE})
  add_executable(${name}-standalone "${src}" $<TARGET_OBJECTS:mayhem_lsan_off>
                 $<TARGET_OBJECTS:mayhem_standalone_main>)
  target_link_libraries(${name}-standalone PRIVATE ${ARGN})
endfunction()

mayhem_fuzzer(fuzz_decode_frames mvfst_codec_decode mvfst_codec_types)
mayhem_fuzzer(fuzz_read_codec mvfst_codec mvfst_codec_decode mvfst_codec_types)
mayhem_fuzzer(fuzz_transport_knobs mvfst_common_transport_knobs)
mayhem_fuzzer(fuzz_app_token mvfst_fizz_server_handshake_handshake_app_token)
mayhem_fuzzer(fuzz_transport_params mvfst_handshake_transport_parameters
              mvfst_fizz_handshake)

# Server-transport harness: built on upstream's test fixture, which needs upstream's test utilities
# (quic/common/test, normally built only with BUILD_TESTS=ON at top level), gmock/gtest (apt) and
# fizz's test support library + test headers (from the pinned fizz dep's source tree).
find_package(GTest REQUIRED)
find_library(MAYHEM_FIZZ_TEST_SUPPORT fizz_test_support REQUIRED)
foreach(p IN LISTS CMAKE_PREFIX_PATH)
  if(EXISTS "${p}/src/fizz/protocol/test/Mocks.h")
    set(MAYHEM_FIZZ_SRC "${p}/src")
  endif()
endforeach()
set(_t "${MVFST_ROOT}/quic/common/test")
add_library(mayhem_test_utils STATIC
  "${_t}/TestPacketBuilders.cpp" "${_t}/TestTransportUtils.cpp" "${_t}/TestUtils.cpp"
  "${_t}/AeadTestUtil.cpp" "${_t}/CryptoTestUtil.cpp")
target_include_directories(mayhem_test_utils PUBLIC "${MAYHEM_FIZZ_SRC}")
target_link_libraries(mayhem_test_utils PUBLIC mvfst mvfst_logging_config "${MAYHEM_FIZZ_TEST_SUPPORT}"
  GTest::gmock GTest::gtest)
mayhem_fuzzer(fuzz_server_transport mayhem_test_utils)
mayhem_fuzzer(fuzz_client_transport mayhem_test_utils)
mayhem_fuzzer(fuzz_server_worker mayhem_test_utils)
