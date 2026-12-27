# SPDX-License-Identifier: GPL-3.0-or-later
set(PMO_MODULE_NAMES
  note_in
  voice_mix
  vca
  mixer
  math
  range
  compare
  hold
  slew
  comb
  function
  convert
  values
  accumulate
  statistics
  logic
  select
  route
  edge
  chance
  clock
  transport
  divider
  counter
  timer
  rhythm
  gate_length
  gate_delay
  random
  quantizer
  follower
  table
  one_pole
  crossfade
  pan
  mid_side
  curve
  sequencer
  segments
  expression
  cc_in
  scope
  meter
  envelope
  noise
  lfo
  analog_osc
  operator
  additive
  wavetable
  filter
  eq
  analog_filter
  drive
  compressor
  chorus
  phaser
  freq_shifter
  delay
  reverb
  string
  modal
  strike
  particles
  blown)

foreach(_name IN LISTS PMO_MODULE_NAMES)
  add_library(pmo_modules_${_name} OBJECT ${_name}/${_name}.cpp)
  target_link_libraries(pmo_modules_${_name} PRIVATE pmo_core)
  target_include_directories(pmo_modules_${_name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
endforeach()
target_sources(pmo_modules_expression PRIVATE expression/formula.cpp)
target_include_directories(pmo_modules_wavetable PRIVATE ${CMAKE_SOURCE_DIR}/third_party/pocketfft)
target_compile_definitions(pmo_modules_wavetable PRIVATE POCKETFFT_NO_MULTITHREADING POCKETFFT_CACHE_SIZE=0)
set(_pmo_wavetable_factory_cpp "${CMAKE_CURRENT_BINARY_DIR}/wavetable_factory.cpp")
file(GLOB_RECURSE _pmo_wavetable_assets LIST_DIRECTORIES false CONFIGURE_DEPENDS
  "${CMAKE_SOURCE_DIR}/third_party/akwf/*")
list(SORT _pmo_wavetable_assets)
add_custom_command(
  OUTPUT "${_pmo_wavetable_factory_cpp}"
  COMMAND pmo-build-wavetables "${CMAKE_SOURCE_DIR}/third_party/akwf" "${_pmo_wavetable_factory_cpp}"
  DEPENDS pmo-build-wavetables ${_pmo_wavetable_assets}
  VERBATIM)
target_sources(pmo_modules_wavetable PRIVATE "${_pmo_wavetable_factory_cpp}")
set_source_files_properties("${_pmo_wavetable_factory_cpp}" PROPERTIES GENERATED TRUE)
set_property(GLOBAL PROPERTY PMO_MODULE_NAMES ${PMO_MODULE_NAMES})

add_library(pmo_modules INTERFACE)
target_link_libraries(pmo_modules INTERFACE pmo_core)
target_include_directories(pmo_modules INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})

function(pmo_link_modules target)
  get_property(_pm_names GLOBAL PROPERTY PMO_MODULE_NAMES)
  foreach(_name IN LISTS _pm_names)
    target_link_libraries(${target} PRIVATE pmo_modules_${_name})
  endforeach()
endfunction()
