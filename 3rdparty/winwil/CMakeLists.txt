add_library(wyvern-wil INTERFACE)
target_include_directories(wyvern-wil INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/include")
add_library(WIL::WIL ALIAS wyvern-wil)
