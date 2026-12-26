# FFmpeg decodes cutscenes, Ogg Vorbis audio and game images, and encodes screenshots and thumbnails.
#
# OMW_FFMPEG_ROOT=<prefix> uses an existing FFmpeg (include/ and lib/ below the prefix) instead of building one: for quick
# local experiments, not for releases. Otherwise FFmpeg's configure/make runs as an ExternalProject, which needs a POSIX
# shell and make: native on Linux and macOS, the NDK / Xcode toolchains when cross compiling for Android / iOS, and MSYS2
# (C:/msys64 or OMW_MSYS2_ROOT, with make, diffutils and nasm; /usr/bin/link.exe renamed away) for MSVC on Windows.
include(ExternalProject)

set(OMW_FFMPEG_ROOT "" CACHE PATH "Use this FFmpeg prefix instead of building FFmpeg from source")
set(OMW_FFMPEG_VERSION n9.1)
set(_omw_ff_libs avformat avcodec swscale swresample avutil)

add_library(omw_ffmpeg INTERFACE)

if(OMW_FFMPEG_ROOT)
	target_include_directories(omw_ffmpeg INTERFACE "${OMW_FFMPEG_ROOT}/include")
	foreach(_l IN LISTS _omw_ff_libs)
		find_library(_omw_ff_${_l} NAMES ${_l} lib${_l} PATHS "${OMW_FFMPEG_ROOT}/lib" NO_DEFAULT_PATH REQUIRED)
		target_link_libraries(omw_ffmpeg INTERFACE "${_omw_ff_${_l}}")
	endforeach()
	if(EXISTS "${OMW_FFMPEG_ROOT}/bin")
		file(GLOB OMW_FFMPEG_DLLS "${OMW_FFMPEG_ROOT}/bin/*.dll")
	endif()
	return()
endif()

set(_omw_ff_prefix "${CMAKE_BINARY_DIR}/ffmpeg-install")

# FFmpeg is LGPL: it is built without --enable-gpl / --enable-nonfree and, by default, as shared libraries that are shipped
# next to the program (DLLs, .so, .dylib), so that users can replace them with their own FFmpeg build.
option(OMW_FFMPEG_SHARED "Build FFmpeg as shared libraries (keeps the LGPL relinking right)" ON)
if(OMW_FFMPEG_SHARED)
	set(_ff_linkage --enable-shared --disable-static)
else()
	set(_ff_linkage --enable-static --disable-shared)
endif()
set(_ff_make_vars "")

# --- Target description -------------------------------------------------------------------------
set(_ff_args
	--disable-everything --disable-programs --disable-doc --disable-avdevice --disable-avfilter --disable-network
	--disable-autodetect --disable-debug --pkg-config=false ${_ff_linkage} --enable-pic
	--enable-avcodec --enable-avformat --enable-swscale --enable-swresample
	--enable-zlib --enable-demuxer=asf,ogg --enable-parser=vc1
	--enable-decoder=wmv3,vc1,wmapro,wmav2,vorbis,webp,png,mjpeg --enable-encoder=png
	"--prefix=${_omw_ff_prefix}")

set(_ff_pre "")
set(_ff_platform_flags "")
set(_ff_env "OMW_UNUSED=1")
set(_ff_system_libs m)
string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" _ff_cpu)
if(CMAKE_OSX_ARCHITECTURES)
	set(_ff_cpu "${CMAKE_OSX_ARCHITECTURES}")
endif()
set(_ff_x86 FALSE)
if(_ff_cpu MATCHES "x86_64|amd64|^x86$|i[3-6]86")
	set(_ff_x86 TRUE)
endif()

if(ANDROID)
	string(REGEX REPLACE "/bin/.*$" "" _ndk_llvm "${CMAKE_C_COMPILER}")
	get_filename_component(_ndk_bin "${CMAKE_C_COMPILER}" DIRECTORY)
	if(ANDROID_ABI STREQUAL "arm64-v8a")
		set(_ff_arch aarch64)
		set(_ff_triple aarch64-linux-android)
	elseif(ANDROID_ABI STREQUAL "x86_64")
		set(_ff_arch x86_64)
		set(_ff_triple x86_64-linux-android)
	else()
		message(FATAL_ERROR "FFmpeg for Android ${ANDROID_ABI}: add the ABI here")
	endif()
	list(APPEND _ff_args --enable-cross-compile --target-os=android "--arch=${_ff_arch}"
		"--cc=${_ndk_bin}/${_ff_triple}${ANDROID_PLATFORM_LEVEL}-clang"
		"--ar=${_ndk_bin}/llvm-ar" "--nm=${_ndk_bin}/llvm-nm" "--ranlib=${_ndk_bin}/llvm-ranlib"
		"--strip=${_ndk_bin}/llvm-strip")
	# FFmpeg's own Android target already names the libraries libavcodec.so (soname and file, no version), which the APK packages.
elseif(IOS)
	execute_process(COMMAND xcrun --sdk iphoneos --show-sdk-path OUTPUT_VARIABLE _ios_sdk OUTPUT_STRIP_TRAILING_WHITESPACE)
	execute_process(COMMAND xcrun --sdk iphoneos --find clang OUTPUT_VARIABLE _ios_cc OUTPUT_STRIP_TRAILING_WHITESPACE)
	set(_ff_platform_flags "-arch arm64 -isysroot ${_ios_sdk} -miphoneos-version-min=${CMAKE_OSX_DEPLOYMENT_TARGET}")
	list(APPEND _ff_args --enable-cross-compile --target-os=darwin --arch=arm64 "--cc=${_ios_cc}")
	set(_ff_x86 FALSE)
	if(OMW_FFMPEG_SHARED)
		list(APPEND _ff_args --install-name-dir=@rpath)
	endif()
	# FFmpeg builds helper programs for the host while it runs. Under Xcode the environment says "iphoneos", which would make
	# the host compiler produce iOS binaries that the Mac kills when they run (make: Error 137); point the host at macOS.
	set(_ff_pre "unset IPHONEOS_DEPLOYMENT_TARGET; export SDKROOT=\"$(xcrun --sdk macosx --show-sdk-path)\"")
elseif(APPLE)
	execute_process(COMMAND xcrun --show-sdk-path OUTPUT_VARIABLE _mac_sdk OUTPUT_STRIP_TRAILING_WHITESPACE)
	set(_ff_platform_flags "-arch ${_ff_cpu} -isysroot ${_mac_sdk}")
	if(CMAKE_OSX_DEPLOYMENT_TARGET)
		string(APPEND _ff_platform_flags " -mmacosx-version-min=${CMAKE_OSX_DEPLOYMENT_TARGET}")
	endif()
	list(APPEND _ff_system_libs "-framework CoreFoundation" "-framework Security")
	if(OMW_FFMPEG_SHARED)
		list(APPEND _ff_args --install-name-dir=@rpath)
	endif()
elseif(WIN32 AND MSVC)
	list(APPEND _ff_args --toolchain=msvc --target-os=win64 --arch=x86_64)
	list(APPEND _ff_system_libs bcrypt ws2_32 user32 ole32)
	# The login shell must keep the PATH, INCLUDE and LIB that vcvars set (cl.exe, link.exe), and stay in the build directory.
	set(_ff_env MSYS2_PATH_TYPE=inherit CHERE_INVOKING=1)
endif()

# x86 needs nasm for the fast paths; without it FFmpeg still builds, just slower.
if(_ff_x86)
	set(_msys_hint "")
	if(WIN32)
		set(_msys_hint "$ENV{OMW_MSYS2_ROOT}/usr/bin" "C:/msys64/usr/bin")
	endif()
	find_program(OMW_NASM nasm HINTS ${_msys_hint})
	if(NOT OMW_NASM)
		list(APPEND _ff_args --disable-x86asm)
		message(STATUS "FFmpeg: nasm not found, building without x86 assembly")
	endif()
endif()

# --- Shell -------------------------------------------------------------------------------------
if(WIN32)
	set(_msys_root "$ENV{OMW_MSYS2_ROOT}")
	if(NOT _msys_root)
		set(_msys_root "C:/msys64")
	endif()
	set(_omw_sh "${_msys_root}/usr/bin/bash.exe")
	if(NOT EXISTS "${_omw_sh}")
		message(FATAL_ERROR "Building FFmpeg on Windows needs MSYS2 (set OMW_MSYS2_ROOT, or OMW_FFMPEG_ROOT to use a "
			"ready-made FFmpeg). Not found: ${_omw_sh}")
	endif()
	set(_omw_sh_args -l)
	# C:/x/y -> /c/x/y for the MSYS shell
	function(omw_msys_path out in)
		if(in MATCHES "^([A-Za-z]):(.*)$")
			string(TOLOWER "${CMAKE_MATCH_1}" _d)
			set(${out} "/${_d}${CMAKE_MATCH_2}" PARENT_SCOPE)
		else()
			set(${out} "${in}" PARENT_SCOPE)
		endif()
	endfunction()
else()
	find_program(_omw_sh bash sh REQUIRED)
	set(_omw_sh_args "")
	function(omw_msys_path out in)
		set(${out} "${in}" PARENT_SCOPE)
	endfunction()
endif()

omw_msys_path(_ff_prefix_sh "${_omw_ff_prefix}")

# Apple and Android use the toolchain's zlib through FFmpeg's --enable-zlib
# probe. Keep the build directory distinct from old static zlib-ng builds.
set(_ff_zlib_id "system")
set(_ff_zlib_deps "")
set(_ff_zlib_archive "")
set(_ff_stage_zlib "")
if(TARGET zlib-ng)
	set(_ff_zlib_id "zlib-ng-${OMW_ZLIB_NG_VERSION};${zlib_BINARY_DIR}")
	set(_ff_zlib_deps DEPENDS zlib-ng)
	set(_ff_zlib_archive "$<TARGET_FILE:zlib-ng>")
endif()
string(SHA256 _ff_config_hash
	"${_ff_args};${_ff_pre};${_ff_env};${_ff_platform_flags};${_ff_zlib_id}")
string(SUBSTRING "${_ff_config_hash}" 0 12 _ff_config_id)
set(_ff_build_dir "${CMAKE_BINARY_DIR}/ffmpeg-build-${OMW_FFMPEG_VERSION}-${_ff_config_id}")
omw_msys_path(_ff_build_sh "${_ff_build_dir}")
if(TARGET zlib-ng)
	# FFmpeg probes z.lib first on MSVC, while zlib-ng builds zlibstatic.lib.
	if(MSVC)
		set(_ff_zlib_name "z.lib")
	else()
		set(_ff_zlib_name "${CMAKE_STATIC_LIBRARY_PREFIX}z${CMAKE_STATIC_LIBRARY_SUFFIX}")
	endif()
	list(APPEND _ff_args "--extra-cflags=${_ff_platform_flags} -I${zlib_BINARY_DIR}"
		"--extra-ldflags=${_ff_platform_flags} -L${_ff_build_dir}/zlib-ng")
	set(_ff_stage_zlib "mkdir -p zlib-ng
archive=\"\$2\"
if ! cmp -s \"\$archive\" 'zlib-ng/${_ff_zlib_name}'; then
  if [ -f config.h ]; then make clean ${_ff_make_vars}; fi
  cp \"\$archive\" 'zlib-ng/${_ff_zlib_name}'
fi")
elseif(_ff_platform_flags)
	list(APPEND _ff_args "--extra-cflags=${_ff_platform_flags}" "--extra-ldflags=${_ff_platform_flags}")
endif()
set(_ff_quoted "")
foreach(_a IN LISTS _ff_args)
	if(WIN32 AND _a MATCHES "^--prefix=(.*)$")
		omw_msys_path(_p "${CMAKE_MATCH_1}")
		set(_a "--prefix=${_p}")
	endif()
	string(REPLACE "'" "'\\''" _a "${_a}")
	string(APPEND _ff_quoted " '${_a}'")
endforeach()

set(_ff_script "${CMAKE_BINARY_DIR}/ffmpeg_build.sh")
file(GENERATE OUTPUT "${_ff_script}" CONTENT
"set -e
${_ff_pre}
cd '${_ff_build_sh}'
${_ff_stage_zlib}
if [ ! -f config.h ]; then
  \"\$1/configure\"${_ff_quoted} || { echo '--- ffbuild/config.log (tail) ---'; tail -n 80 ffbuild/config.log; echo 'PATH='\"\$PATH\"; exit 1; }
fi
make -j\"\$(nproc 2>/dev/null || sysctl -n hw.ncpu)\" ${_ff_make_vars}
make install ${_ff_make_vars}
ls '${_ff_prefix_sh}/lib' '${_ff_prefix_sh}/bin' 2>&1 | head -40
mkdir -p '${_ff_prefix_sh}/licenses'
cp \"\$1\"/COPYING.LGPLv2.1 \"\$1\"/LICENSE.md '${_ff_prefix_sh}/licenses/'
")
omw_msys_path(_ff_script_sh "${_ff_script}")
set(_ff_src_dir "${CMAKE_BINARY_DIR}/ffmpeg-src")
omw_msys_path(_ff_src_sh "${_ff_src_dir}")

# --- The files to link against (import libraries / unversioned links / archives) ---------------------
if(MSVC)
	set(_ff_suf_ ".lib")
	set(_ff_pfx_ "")
elseif(OMW_FFMPEG_SHARED)
	set(_ff_pfx_ "lib")
	set(_ff_suf_ "${CMAKE_SHARED_LIBRARY_SUFFIX}")
else()
	set(_ff_pfx_ "lib")
	set(_ff_suf_ ".a")
endif()
set(_ff_link_files "")
set(_ff_link_dir "${_omw_ff_prefix}/lib")
if(MSVC AND OMW_FFMPEG_SHARED)
	set(_ff_link_dir "${_omw_ff_prefix}/bin") # FFmpeg installs the import libraries next to the DLLs
endif()
foreach(_l IN LISTS _omw_ff_libs)
	list(APPEND _ff_link_files "${_ff_link_dir}/${_ff_pfx_}${_l}${_ff_suf_}")
endforeach()
set(_ff_byproducts ${_ff_link_files})
# Where the runtime libraries land (to be shipped / found at run time).
if(WIN32)
	set(OMW_FFMPEG_RUNTIME_DIR "${_omw_ff_prefix}/bin")
else()
	set(OMW_FFMPEG_RUNTIME_DIR "${_omw_ff_prefix}/lib")
endif()
set(OMW_FFMPEG_LICENSE_DIR "${_omw_ff_prefix}/licenses")

file(MAKE_DIRECTORY "${_ff_build_dir}" "${_omw_ff_prefix}/include")

ExternalProject_Add(ffmpeg_ext
	URL https://github.com/FFmpeg/FFmpeg/archive/refs/tags/${OMW_FFMPEG_VERSION}.tar.gz
	URL_HASH SHA256=0ac7c9b9806b58eda00a528dcba316a2f33d291d949438900efa811d04b051bd
	DOWNLOAD_EXTRACT_TIMESTAMP TRUE
	SOURCE_DIR "${_ff_src_dir}"
	BINARY_DIR "${_ff_build_dir}"
	CONFIGURE_COMMAND ""
	${_ff_zlib_deps}
	BUILD_COMMAND ${CMAKE_COMMAND} -E env ${_ff_env} "${_omw_sh}" ${_omw_sh_args} "${_ff_script_sh}" "${_ff_src_sh}" ${_ff_zlib_archive}
	INSTALL_COMMAND ""
	BUILD_BYPRODUCTS ${_ff_byproducts}
	USES_TERMINAL_BUILD TRUE)
ExternalProject_Add_StepDependencies(ffmpeg_ext build "${_ff_script}" ${_ff_zlib_archive})

target_include_directories(omw_ffmpeg INTERFACE "${_omw_ff_prefix}/include")
add_dependencies(omw_ffmpeg ffmpeg_ext)
target_link_libraries(omw_ffmpeg INTERFACE ${_ff_link_files})
if(NOT OMW_FFMPEG_SHARED)
	target_link_libraries(omw_ffmpeg INTERFACE ${_ff_system_libs} ZLIB::ZLIB)
endif()
