cmake_minimum_required(VERSION 3.20)
project(iterative_vm C CXX ASM)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# Shared tools
add_library(lama_common STATIC
  src/common/bytecode.cpp src/common/opcodes.cpp src/common/decoder.cpp src/common/verifier.cpp)
target_include_directories(lama_common PUBLIC src/common)
target_compile_options(lama_common PRIVATE -Wall -Wextra)

# Lama C runtime, linked statically.
set(RT ${CMAKE_CURRENT_SOURCE_DIR}/../runtime)
add_library(lama_runtime STATIC ${RT}/gc.c ${RT}/runtime.c ${RT}/printf.S)
target_compile_options(lama_runtime PRIVATE
  $<$<COMPILE_LANGUAGE:C>:-std=c11 -O3 -g -fstack-protector-all -Wno-shift-negative-value>
  $<$<COMPILE_LANGUAGE:ASM>:-Wa,--noexecstack>)

add_executable(lamai
  src/vm/main.cpp src/vm/vm.cpp src/vm/builtins.cpp src/vm/api_check.cpp)
# Make runtime_common.h available only for api_check.cpp.
set_source_files_properties(src/vm/api_check.cpp PROPERTIES INCLUDE_DIRECTORIES ${RT})
target_compile_options(lamai PRIVATE -Wall -Wextra)
target_link_libraries(lamai PRIVATE lama_common lama_runtime)

add_executable(lama-analyzer
  src/analyzer/main.cpp src/analyzer/sequences.cpp)
target_compile_options(lama-analyzer PRIVATE -Wall -Wextra)
target_link_libraries(lama-analyzer PRIVATE lama_common)

option(LAMAI_DEBUG "Enable assertions and debug diagnostics" OFF)
if (LAMAI_DEBUG)
  target_compile_options(lama_common PRIVATE -UNDEBUG)
  target_compile_options(lamai PRIVATE -UNDEBUG)
endif()

option(LAMAI_VERIFY "Enable bytecode verification" ON)
if (LAMAI_VERIFY)
  target_compile_options(lama_common PRIVATE -DLAMAI_VERIFY)
  target_compile_options(lamai PRIVATE -DLAMAI_VERIFY)
endif()

# Sanitizer build of the interpreter (the C runtime stays uninstrumented)
option(LAMAI_SANITIZE "Build lamai with AddressSanitizer and UBSan" OFF)
if (LAMAI_SANITIZE)
  target_compile_options(lamai PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -O1)
  target_link_options(lamai PRIVATE -fsanitize=address,undefined)
endif()
