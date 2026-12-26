# Third-party code, fetched as source and built by this project (no package manager involved), with everything the engine
# does not use switched off. Versions are pinned by URL + SHA-256. FFmpeg is separate (cmake/FFmpeg.cmake).
include(FetchContent)
set(FETCHCONTENT_QUIET OFF)

# Libraries are linked statically, except SDL3 on Android, where SDL's Java side loads libSDL3.so.
set(BUILD_SHARED_LIBS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_POLICY_VERSION_MINIMUM 3.5) # old third-party CMakeLists

# --- SDL3: window, input, audio device, GPU (Vulkan / Direct3D 12 / Metal) ----------------------
if(ANDROID)
	set(SDL_SHARED ON CACHE BOOL "" FORCE)
	set(SDL_STATIC OFF CACHE BOOL "" FORCE)
else()
	set(SDL_SHARED OFF CACHE BOOL "" FORCE)
	set(SDL_STATIC ON CACHE BOOL "" FORCE)
endif()
foreach(_opt SDL_TESTS SDL_TEST_LIBRARY SDL_EXAMPLES SDL_INSTALL SDL_UNINSTALL SDL_INSTALL_DOCS
		SDL_CAMERA SDL_SENSOR SDL_HAPTIC SDL_POWER SDL_DIALOG SDL_TRAY SDL_RENDER SDL_OFFSCREEN
		SDL_DUMMYVIDEO SDL_DUMMYAUDIO SDL_OPENGL SDL_OPENGLES SDL_KMSDRM SDL_RPI SDL_PIPEWIRE SDL_JACK SDL_SNDIO)
	set(${_opt} OFF CACHE BOOL "" FORCE)
endforeach()
if(NOT ANDROID)
	set(SDL_JOYSTICK OFF CACHE BOOL "" FORCE) # the game reads keyboard and mouse only
	set(SDL_HIDAPI OFF CACHE BOOL "" FORCE)
endif()
set(SDL_GPU ON CACHE BOOL "" FORCE)
set(SDL_VULKAN ON CACHE BOOL "" FORCE)
FetchContent_Declare(SDL3
	URL https://github.com/libsdl-org/SDL/releases/download/release-3.4.22/SDL3-3.4.22.tar.gz
	URL_HASH SHA256=60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427
	DOWNLOAD_EXTRACT_TIMESTAMP FALSE
	EXCLUDE_FROM_ALL)

# --- zstd: the archives are zstd-compressed; only decompression is used ---------------------------
foreach(_opt ZSTD_BUILD_PROGRAMS ZSTD_BUILD_CONTRIB ZSTD_BUILD_TESTS ZSTD_BUILD_SHARED ZSTD_BUILD_COMPRESSOR
		ZSTD_BUILD_DICTBUILDER ZSTD_BUILD_DEPRECATED ZSTD_LEGACY_SUPPORT ZSTD_MULTITHREAD_SUPPORT)
	set(${_opt} OFF CACHE BOOL "" FORCE)
endforeach()
set(ZSTD_BUILD_STATIC ON CACHE BOOL "" FORCE)
set(ZSTD_BUILD_DECOMPRESSOR ON CACHE BOOL "" FORCE)
FetchContent_Declare(zstd
	URL https://github.com/facebook/zstd/releases/download/v1.6.0/zstd-1.6.0.tar.gz
	URL_HASH SHA256=2ba599ae2a257976278e7e71e998433a387bfd18aa7b78678229fd5d84f5e9b8
	DOWNLOAD_EXTRACT_TIMESTAMP FALSE
	SOURCE_SUBDIR build/cmake
	EXCLUDE_FROM_ALL)

# --- zlib: raw DEFLATE (NPK2), PNG (FFmpeg) and compressed fonts (FreeType) -----------------------
if(APPLE OR ANDROID)
	# Use the target SDK/NDK for both omw_archive and FreeType.
	set(ZLIB_USE_STATIC_LIBS OFF)
	find_package(ZLIB REQUIRED MODULE)
	if(IOS AND ZLIB_INCLUDE_DIR MATCHES "[.]sdk/usr/include/?$")
		# The SDK already provides zlib.h. Adding its C headers via -isystem
		# ahead of libc++ breaks <cstddef> with the Xcode generator.
		set_property(TARGET ZLIB::ZLIB PROPERTY INTERFACE_INCLUDE_DIRECTORIES "")
	endif()
	# An incremental build may still have the previous bundled license.
	file(REMOVE "${CMAKE_BINARY_DIR}/licenses/zlib-ng-LICENSE.md")
else()
	set(OMW_ZLIB_NG_VERSION 2.3.3)
	FetchContent_Declare(ZLIB
		URL https://codeload.github.com/zlib-ng/zlib-ng/tar.gz/refs/tags/${OMW_ZLIB_NG_VERSION}
		URL_HASH SHA256=f9c65aa9c852eb8255b636fd9f07ce1c406f061ec19a2e7d508b318ca0c907d1
		DOWNLOAD_EXTRACT_TIMESTAMP FALSE
		EXCLUDE_FROM_ALL
		OVERRIDE_FIND_PACKAGE)

	function(omw_add_zlib_ng)
		set(ZLIB_COMPAT ON)
		set(BUILD_TESTING OFF)
		FetchContent_MakeAvailable(ZLIB)
	endfunction()
	omw_add_zlib_ng()
	FetchContent_GetProperties(ZLIB)
	add_library(ZLIB::ZLIB ALIAS zlib-ng)
	configure_file("${zlib_SOURCE_DIR}/LICENSE.md" "${CMAKE_BINARY_DIR}/licenses/zlib-ng-LICENSE.md" COPYONLY)
endif()

# --- FreeType: font metrics and outline rasterization for the script text API ----------------------
set(FT_DISABLE_ZLIB OFF CACHE BOOL "" FORCE)
foreach(_opt FT_DISABLE_BZIP2 FT_DISABLE_PNG FT_DISABLE_HARFBUZZ FT_DISABLE_BROTLI)
	set(${_opt} ON CACHE BOOL "" FORCE)
endforeach()
set(FT_REQUIRE_ZLIB ON CACHE BOOL "" FORCE)
FetchContent_Declare(freetype
	URL https://codeload.github.com/freetype/freetype/tar.gz/refs/tags/VER-2-15-0
	URL_HASH SHA256=87c7f1f8699b91e89f773f7dcfa505b044e1dae67f62a55d4e29c3afdcac4fb8
	DOWNLOAD_EXTRACT_TIMESTAMP FALSE
	EXCLUDE_FROM_ALL)

FetchContent_MakeAvailable(SDL3 zstd freetype)
# FFmpeg handles image decoding and PNG output, so omit SDL's bundled stb_image and PNG writer.
foreach(_sdl_target SDL3-static SDL3-shared)
	if(TARGET ${_sdl_target})
		target_compile_definitions(${_sdl_target} PRIVATE SDL_DISABLE_STB)
	endif()
endforeach()
configure_file("${freetype_SOURCE_DIR}/docs/FTL.TXT" "${CMAKE_BINARY_DIR}/licenses/FreeType-FTL.txt" COPYONLY)

if(NOT TARGET zstd::libzstd_static)
	add_library(zstd::libzstd_static ALIAS libzstd_static)
endif()
include(cmake/FFmpeg.cmake)
