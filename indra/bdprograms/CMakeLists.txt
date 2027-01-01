# -*- cmake -*-
# Lets programs on this computer use the viewer: everything that needs no viewer code.

project(bdprograms)

include(00-Common)
include(LLCommon)
include(OpenSSL)
include(ZLIBNG)
include(websocketpp)

set(bdprograms_SOURCE_FILES
    bdaccess.cpp
    bddeletes.cpp
    bdevents.cpp
    bdhttpserver.cpp
    bdprompts.cpp
    bdprotocol.cpp
    bdquestions.cpp
    bdqueue.cpp
    bdrules.cpp
    bdprepared.cpp
    bdwords.cpp
    )

set(bdprograms_HEADER_FILES
    CMakeLists.txt
    bdaccess.h
    bdcommand.h
    bddeletes.h
    bdevents.h
    bdhttpserver.h
    bdprompts.h
    bdprotocol.h
    bdquestions.h
    bdqueue.h
    bdrules.h
    bdprepared.h
    bdwords.h
    )

add_library(bdprograms ${bdprograms_SOURCE_FILES} ${bdprograms_HEADER_FILES})
target_link_libraries(bdprograms llmath llcommon ll::openssl ll::zlib-ng ll::websocketpp)
target_include_directories(bdprograms INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})

if (USE_PRECOMPILED_HEADERS)
  target_precompile_headers(bdprograms REUSE_FROM llprecompiled)
endif ()

# These tests are quick and need no other part of the viewer: build the target bdprograms_test and run it.
option(BD_TESTS "Build the tests of bdprograms" OFF)
if (BD_TESTS)
  include(Tut)
  add_executable(bdprograms_test
      tests/bdprograms_test.cpp
      tests/bdaccess_test.cpp
      tests/bddeletes_test.cpp
      tests/bdhttpserver_test.cpp
      tests/bdprompts_test.cpp
      tests/bdprotocol_test.cpp
      tests/bdquestions_test.cpp
      tests/bdqueue_test.cpp
      tests/bdrules_test.cpp
      tests/bdprepared_test.cpp
      tests/bdwords_test.cpp
      )
  set_target_properties(bdprograms_test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${EXE_STAGING_DIR}" FOLDER "Tests")
  if (WINDOWS)
    set_target_properties(bdprograms_test PROPERTIES LINK_FLAGS "/debug /NODEFAULTLIB:LIBCMT /SUBSYSTEM:CONSOLE")
  endif ()
  target_link_libraries(bdprograms_test bdprograms llcommon)
endif ()
