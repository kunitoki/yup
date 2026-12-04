# ==============================================================================
#
#  This file is part of the YUP library.
#  Copyright (c) 2026 - kunitoki@gmail.com
#
#  YUP is an open source library subject to open-source licensing.
#
#  The code included in this file is provided under the terms of the ISC license
#  http://www.isc.org/downloads/software-support-policy/isc-license. Permission
#  to use, copy, modify, and/or distribute this software for any purpose with or
#  without fee is hereby granted provided that the above copyright notice and
#  this permission notice appear in all copies.
#
#  YUP IS PROVIDED "AS IS" WITHOUT ANY WARRANTY, AND ALL WARRANTIES, WHETHER
#  EXPRESSED OR IMPLIED, INCLUDING MERCHANTABILITY AND FITNESS FOR PURPOSE, ARE
#  DISCLAIMED.
#
# ==============================================================================

# Writes the bytes of a file as the initializer list of a C array, at build time.
#
#   cmake -DINPUT=<file> -DOUTPUT=<file> -P yup_embed_file.cmake

foreach (required_variable INPUT OUTPUT)
    if (NOT DEFINED ${required_variable})
        message (FATAL_ERROR "yup_embed_file: ${required_variable} is required")
    endif()
endforeach()

include ("${CMAKE_CURRENT_LIST_DIR}/../yup_utilities.cmake")

_yup_file_to_byte_array ("${INPUT}" byte_array)
file (WRITE "${OUTPUT}" "${byte_array}")
