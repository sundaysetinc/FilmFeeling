cmake_minimum_required(VERSION 3.20)
project(FilmFeeling CXX)
# C++14: the OpenFX 1.4 support library uses exception specifications that C++17 removed.
set(CMAKE_CXX_STANDARD 14)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# OpenFX API headers and C++ support library (BSD licence), pinned to the 1.4 release.
include(FetchContent)
FetchContent_Declare(openfx
  GIT_REPOSITORY https://github.com/AcademySoftwareFoundation/openfx.git
  GIT_TAG OFX_Release_1_4_TAG
  GIT_SHALLOW TRUE)
FetchContent_GetProperties(openfx)
if(NOT openfx_POPULATED)
  FetchContent_Populate(openfx)
endif()
set(OFX_SUPPORT ${openfx_SOURCE_DIR}/Support/Library)

add_library(FilmFeeling MODULE
  src/FilmFeelingPlugin.cpp
  ${OFX_SUPPORT}/ofxsCore.cpp
  ${OFX_SUPPORT}/ofxsImageEffect.cpp
  ${OFX_SUPPORT}/ofxsInteract.cpp
  ${OFX_SUPPORT}/ofxsLog.cpp
  ${OFX_SUPPORT}/ofxsMultiThread.cpp
  ${OFX_SUPPORT}/ofxsParams.cpp
  ${OFX_SUPPORT}/ofxsProperty.cpp
  ${OFX_SUPPORT}/ofxsPropertyValidation.cpp)
target_include_directories(FilmFeeling PRIVATE src
  ${openfx_SOURCE_DIR}/include ${openfx_SOURCE_DIR}/Support/include ${OFX_SUPPORT})
find_package(Threads REQUIRED)
target_link_libraries(FilmFeeling PRIVATE Threads::Threads)

# OFX bundle layout: FilmFeeling.ofx.bundle/Contents/<arch>/FilmFeeling.ofx
if(APPLE)
  set(OFX_ARCH MacOS)
elseif(WIN32)
  set(OFX_ARCH Win64)
else()
  set(OFX_ARCH Linux-x86-64)
endif()
set(BUNDLE_DIR ${CMAKE_BINARY_DIR}/FilmFeeling.ofx.bundle)
set_target_properties(FilmFeeling PROPERTIES
  PREFIX "" SUFFIX ".ofx"
  LIBRARY_OUTPUT_DIRECTORY ${BUNDLE_DIR}/Contents/${OFX_ARCH}
  CXX_VISIBILITY_PRESET hidden)
if(APPLE)
  configure_file(resources/Info.plist ${BUNDLE_DIR}/Contents/Info.plist COPYONLY)
  # Export only the two OFX entry points.
  target_link_options(FilmFeeling PRIVATE
    -Wl,-exported_symbol,_OfxGetNumberOfPlugins -Wl,-exported_symbol,_OfxGetPlugin)
endif()

# Film LUTs baked by film_models/bake.py (third argument), copied into Contents/Resources.
set(FILM_LUT_DIR "" CACHE PATH "Folder with the .fflut files for the film looks")
if(FILM_LUT_DIR)
  file(GLOB FILM_LUTS ${FILM_LUT_DIR}/*.fflut)
  list(LENGTH FILM_LUTS N_FILM_LUTS)
  if(NOT N_FILM_LUTS EQUAL 4)
    message(FATAL_ERROR "Expected 4 .fflut files in ${FILM_LUT_DIR}, found ${N_FILM_LUTS}")
  endif()
  add_custom_command(TARGET FilmFeeling POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory ${BUNDLE_DIR}/Contents/Resources
    COMMAND ${CMAKE_COMMAND} -E copy ${FILM_LUTS} ${BUNDLE_DIR}/Contents/Resources/)
else()
  message(WARNING "FILM_LUT_DIR not set: the Print and Trichrome looks will report missing data")
endif()

add_executable(make_lut tools/make_lut.cpp)
add_executable(ff_raw tools/ff_raw.cpp)
