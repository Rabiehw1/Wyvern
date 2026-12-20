add_executable(wyvern-gsrunner)

if (PACKAGE_MODE)
	install(TARGETS wyvern-gsrunner DESTINATION ${CMAKE_INSTALL_BINDIR})
else()
	install(TARGETS wyvern-gsrunner DESTINATION ${CMAKE_SOURCE_DIR}/bin)
endif()

target_sources(wyvern-gsrunner PRIVATE
	Main.cpp
)

target_include_directories(wyvern-gsrunner PRIVATE
	"${CMAKE_BINARY_DIR}/common/include"
	"${CMAKE_SOURCE_DIR}/wyvern"
)

target_link_libraries(wyvern-gsrunner PRIVATE
	WYVERN_FLAGS
	Wyvern
)
