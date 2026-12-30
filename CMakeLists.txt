cmake_minimum_required(VERSION 3.21)
project(irrlicht VERSION 1.8.5 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

option(IRRLICHT_BUILD_EXAMPLES "Build the examples" ON)
option(IRRLICHT_BUILD_TESTS "Build the tests" ON)

find_program(MOLD_PROGRAM mold)
if(MOLD_PROGRAM AND CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT MSVC)
  add_link_options(-fuse-ld=mold)
endif()

set(PRISMA_BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory(external/prisma)
set(PLATFORM_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(PLATFORM_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
add_subdirectory(external/prisma/external/zen_plataform EXCLUDE_FROM_ALL)

set(PRISMA_ROOT_DIR ${PROJECT_SOURCE_DIR}/external/prisma)
set(PRISMA_SHADER_INCLUDE_DIR ${PROJECT_SOURCE_DIR}/shaders)
include(external/prisma/cmake/PrismaShaders.cmake)
if(NOT PRISMA_SHADER_TOOLS)
  message(FATAL_ERROR "irrlicht needs glslangValidator and spirv-cross")
endif()

set(SOURCE_DIR ${PROJECT_SOURCE_DIR}/source/Irrlicht)
file(GLOB IRRLICHT_SOURCES CONFIGURE_DEPENDS ${SOURCE_DIR}/*.cpp)

set(ZLIB_SOURCES adler32 compress crc32 deflate inffast inflate inftrees trees uncompr zutil)
list(TRANSFORM ZLIB_SOURCES REPLACE "(.+)" "${SOURCE_DIR}/zlib/\\1.c")
set(JPEG_SOURCES jcapimin jcapistd jccoefct jccolor jcdctmgr jchuff jcinit jcmainct jcmarker
  jcmaster jcomapi jcparam jcprepct jcsample jctrans jdapimin jdapistd jdatadst jdatasrc
  jdcoefct jdcolor jddctmgr jdhuff jdinput jdmainct jdmarker jdmaster jdmerge jdpostct
  jdsample jdtrans jerror jfdctflt jfdctfst jfdctint jidctflt jidctfst jidctint jmemmgr
  jmemnobs jquant1 jquant2 jutils jcarith jdarith jaricom)
list(TRANSFORM JPEG_SOURCES REPLACE "(.+)" "${SOURCE_DIR}/jpeglib/\\1.c")
set(PNG_SOURCES png pngerror pngget pngmem pngpread pngread pngrio pngrtran pngrutil pngset
  pngtrans pngwio pngwrite pngwtran pngwutil)
list(TRANSFORM PNG_SOURCES REPLACE "(.+)" "${SOURCE_DIR}/libpng/\\1.c")
set(BZIP2_SOURCES blocksort huffman crctable randtable bzcompress decompress bzlib)
list(TRANSFORM BZIP2_SOURCES REPLACE "(.+)" "${SOURCE_DIR}/bzip2/\\1.c")
file(GLOB AES_SOURCES CONFIGURE_DEPENDS ${SOURCE_DIR}/aesGladman/*.cpp)

add_library(irrlicht STATIC ${IRRLICHT_SOURCES} ${ZLIB_SOURCES} ${JPEG_SOURCES} ${PNG_SOURCES}
  ${BZIP2_SOURCES} ${SOURCE_DIR}/lzma/LzmaDec.c ${AES_SOURCES})
target_include_directories(irrlicht PUBLIC ${PROJECT_SOURCE_DIR}/include
  PRIVATE ${SOURCE_DIR} ${SOURCE_DIR}/zlib ${SOURCE_DIR}/jpeglib ${SOURCE_DIR}/libpng)
target_compile_definitions(irrlicht PUBLIC _IRR_STATIC_LIB_
  PRIVATE PNG_THREAD_UNSAFE_OK PNG_NO_MMX_CODE PNG_NO_MNG_FEATURES)
if(NOT MSVC)
  target_compile_options(irrlicht PRIVATE $<$<COMPILE_LANGUAGE:CXX>:-fno-exceptions -fno-rtti>)
endif()
target_link_libraries(irrlicht PRIVATE prisma platform glslang glslang-default-resource-limits)
target_include_directories(irrlicht PRIVATE ${PROJECT_SOURCE_DIR}/external/glslang)
prisma_shaders(irrlicht shaders/irr3d.vert shaders/irr3d.frag shaders/irr2d.vert shaders/irr2d.frag shaders/shadow.vert shaders/shadow.frag shaders/present.vert shaders/present.frag)
foreach(stage vert frag)
  prisma_shader_variant(irrlicht NAME irr3d_fixed.${stage} SOURCE shaders/irr3d.${stage}
    DEFINES "#define IRR_SHADER_STAGES 1\n"
    DEPENDS ${PROJECT_SOURCE_DIR}/shaders/irr3d.glsl)
endforeach()

# compiles the shaders of an application when it hands them over
set(ENABLE_OPT OFF CACHE BOOL "" FORCE)
set(ENABLE_HLSL OFF CACHE BOOL "" FORCE)
set(ENABLE_GLSLANG_BINARIES OFF CACHE BOOL "" FORCE)
set(GLSLANG_TESTS OFF CACHE BOOL "" FORCE)
set(GLSLANG_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
add_subdirectory(external/glslang EXCLUDE_FROM_ALL)

# the headless OpenGL context prisma's tests use
find_package(OpenGL COMPONENTS EGL)
if(TARGET OpenGL::EGL)
  target_compile_definitions(irrlicht PRIVATE IRR_HAS_EGL)
  target_include_directories(irrlicht PRIVATE ${PRISMA_ROOT_DIR}/tests)
  target_link_libraries(irrlicht PRIVATE OpenGL::EGL)
endif()

if(IRRLICHT_BUILD_EXAMPLES)
  add_subdirectory(examples)
endif()
if(IRRLICHT_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
