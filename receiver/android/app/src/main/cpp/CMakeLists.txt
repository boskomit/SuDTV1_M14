cmake_minimum_required(VERSION 3.22)
project(m14jni LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
# Same portable core that the host tests build (TR-01): no Android types inside it.
set(CORE ${CMAKE_CURRENT_SOURCE_DIR}/../../../../../native/core)
add_library(m14_core STATIC ${CORE}/src/timeline.cpp ${CORE}/src/psi.cpp ${CORE}/src/controller.cpp)
target_include_directories(m14_core PUBLIC ${CORE}/include)
add_library(m14jni SHARED jni_bridge.cpp)
target_link_libraries(m14jni m14_core android log)
