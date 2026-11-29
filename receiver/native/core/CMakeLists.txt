# Portable core: no Android, JNI or GStreamer headers (TR-01, TR-03).
add_library(m14_core STATIC
  src/timeline.cpp
  src/psi.cpp
  src/controller.cpp
  src/metadata.cpp
  src/repository.cpp
  src/receiver.cpp
  src/pts.cpp
  src/psi_worker.cpp)
target_include_directories(m14_core PUBLIC include ${CMAKE_CURRENT_SOURCE_DIR}/../../../third_party)
find_package(Threads REQUIRED)
target_link_libraries(m14_core PUBLIC Threads::Threads)
