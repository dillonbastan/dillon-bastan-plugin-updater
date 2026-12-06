cmake_minimum_required(VERSION 3.26)

project(DillonBastanPluginUpdater VERSION 1.0.1)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/resources/helper-revision.txt" DBUP_HELPER_REVISION)
string(STRIP "${DBUP_HELPER_REVISION}" DBUP_HELPER_REVISION)
if(NOT CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
	set(DBUP_HELPER_REVISION "${DBUP_HELPER_REVISION}" PARENT_SCOPE)
endif()

if(NOT TARGET juce::juce_core)
	if(NOT DBUP_JUCE_SOURCE_DIR)
		message(FATAL_ERROR "DBUP_JUCE_SOURCE_DIR is required")
	endif()
	add_subdirectory("${DBUP_JUCE_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/JUCE")
endif()

add_library(DillonBastanUpdaterCrypto STATIC
	third_party/monocypher/monocypher.c
	third_party/monocypher/monocypher-ed25519.c
)

target_include_directories(DillonBastanUpdaterCrypto PUBLIC third_party/monocypher)
set_target_properties(DillonBastanUpdaterCrypto PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_library(DillonBastanUpdaterCommon STATIC
	src/Manifest.cpp
	src/Manifest.h
	src/Paths.cpp
	src/Paths.h
	src/Products.cpp
	src/Products.h
	src/Protocol.cpp
	src/Protocol.h
	src/State.cpp
	src/State.h
)

target_include_directories(DillonBastanUpdaterCommon PUBLIC include PRIVATE src)
target_compile_features(DillonBastanUpdaterCommon PUBLIC cxx_std_17)
set_target_properties(DillonBastanUpdaterCommon PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(DillonBastanUpdaterCommon PUBLIC
	DillonBastanUpdaterCrypto
	juce::juce_core
	juce::juce_cryptography
)

add_library(DillonBastanUpdaterClient STATIC
	src/Client.cpp
)

target_include_directories(DillonBastanUpdaterClient PUBLIC include PRIVATE src)
target_compile_features(DillonBastanUpdaterClient PUBLIC cxx_std_17)
set_target_properties(DillonBastanUpdaterClient PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(DillonBastanUpdaterClient PUBLIC DillonBastanUpdaterCommon)

if(APPLE)
	target_sources(DillonBastanUpdaterClient PRIVATE src/platform/ClientMac.mm)
	target_link_libraries(DillonBastanUpdaterClient PRIVATE
		"-framework Foundation"
		"-framework ServiceManagement"
	)
elseif(WIN32)
	target_sources(DillonBastanUpdaterClient PRIVATE src/platform/ClientWindows.cpp)
else()
	target_sources(DillonBastanUpdaterClient PRIVATE src/platform/ClientLinux.cpp)
endif()

add_executable(DillonBastanUpdaterService
	src/Service.cpp
	src/Service.h
	src/ServiceMain.cpp
	src/ServicePlatform.h
)

target_include_directories(DillonBastanUpdaterService PRIVATE include src)
target_compile_features(DillonBastanUpdaterService PRIVATE cxx_std_17)
target_compile_definitions(DillonBastanUpdaterService PRIVATE
	JUCE_USE_CURL=0
	JUCE_WEB_BROWSER=0
)
target_link_libraries(DillonBastanUpdaterService PRIVATE DillonBastanUpdaterCommon)

if(APPLE)
	target_sources(DillonBastanUpdaterService PRIVATE src/platform/ServiceMac.mm)
	target_link_libraries(DillonBastanUpdaterService PRIVATE
		"-framework Foundation"
		"-framework Security"
	)

	add_executable(DillonBastanUpdater MACOSX_BUNDLE src/platform/RegistrarMac.mm)
	target_compile_features(DillonBastanUpdater PRIVATE cxx_std_17)
	target_link_libraries(DillonBastanUpdater PRIVATE
		"-framework Foundation"
		"-framework ServiceManagement"
	)
	set_target_properties(DillonBastanUpdater PROPERTIES
		OUTPUT_NAME "Dillon Bastan Updater"
		MACOSX_BUNDLE_BUNDLE_NAME "Dillon Bastan Updater"
		MACOSX_BUNDLE_GUI_IDENTIFIER "com.dillonbastan.plugin-updater.registrar"
		MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/resources/macOS/Info.plist.in"
	)
	add_dependencies(DillonBastanUpdater DillonBastanUpdaterService)
	add_custom_command(TARGET DillonBastanUpdaterService POST_BUILD
		COMMAND "${CMAKE_COMMAND}" -E make_directory
			"$<TARGET_BUNDLE_DIR:DillonBastanUpdater>/Contents/Resources"
		COMMAND "${CMAKE_COMMAND}" -E copy
			"$<TARGET_FILE:DillonBastanUpdaterService>"
			"$<TARGET_BUNDLE_DIR:DillonBastanUpdater>/Contents/Resources/DillonBastanUpdaterService"
	)
	add_custom_command(TARGET DillonBastanUpdater POST_BUILD
		COMMAND "${CMAKE_COMMAND}" -E make_directory
			"$<TARGET_BUNDLE_DIR:DillonBastanUpdater>/Contents/Library/LaunchDaemons"
		COMMAND "${CMAKE_COMMAND}" -E copy
			"${CMAKE_CURRENT_SOURCE_DIR}/resources/macOS/com.dillonbastan.plugin-updater.plist"
			"$<TARGET_BUNDLE_DIR:DillonBastanUpdater>/Contents/Library/LaunchDaemons/com.dillonbastan.plugin-updater.plist"
	)
elseif(WIN32)
	target_sources(DillonBastanUpdaterService PRIVATE src/platform/ServiceWindows.cpp)
	target_link_libraries(DillonBastanUpdaterService PRIVATE advapi32 crypt32 wintrust)
	configure_file(resources/configure-service.ps1 configure-service.ps1 COPYONLY)
else()
	target_sources(DillonBastanUpdaterService PRIVATE src/platform/ServiceLinux.cpp)
endif()
