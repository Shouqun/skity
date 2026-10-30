# Copyright 2021 The Lynx Authors. All rights reserved.
# Licensed under the Apache License Version 2.0 that can be found in the
# LICENSE file in the root directory of this source tree.


set(SKITY_GOLDEN_SHAPE_SOURCES
  ${CMAKE_CURRENT_LIST_DIR}/shape.cc
  ${CMAKE_CURRENT_LIST_DIR}/initial_color_clear.cc
  ${CMAKE_CURRENT_LIST_DIR}/rect_geometry.cc
)
# The C path-builder comparison needs the C API, which the C++ allocation
# recovery profile does not build.
if(NOT SKITY_CPP_ALLOCATION_RECOVERY)
  list(APPEND SKITY_GOLDEN_SHAPE_SOURCES ${CMAKE_CURRENT_LIST_DIR}/path_builder.cc)
endif()

add_golden_test_shape(
  NAME shape
  SOURCES ${SKITY_GOLDEN_SHAPE_SOURCES}
)
