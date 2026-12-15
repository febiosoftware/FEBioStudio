cmake_minimum_required(VERSION 3.18.0)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Homebrew bottles on the arm64 build host are compiled against the macOS 26
# SDK, so 26.0 is the real floor there. LSMinimumSystemVersion in
# ci/macOS/Info.plist follows this value automatically; keep FEBio's own
# deployment target in sync, or the app installs on older systems and then
# dies on a missing symbol. x86_64 builds keep CMake's default so they still run on Intel
# Macs that cannot run macOS 26. This must come before project(), which
# otherwise fills in the host's macOS version. -DCMAKE_OSX_DEPLOYMENT_TARGET
# overrides it.
if(CMAKE_HOST_APPLE AND NOT DEFINED CACHE{CMAKE_OSX_DEPLOYMENT_TARGET})
    set(_target_arch "${CMAKE_OSX_ARCHITECTURES}")
    if(NOT _target_arch)
        # Same test CMake uses for CMAKE_HOST_SYSTEM_PROCESSOR, so this agrees
        # with the architecture default below even under Rosetta.
        execute_process(COMMAND sysctl -q -n hw.optional.arm64
            OUTPUT_VARIABLE _host_is_arm64 OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
        if(_host_is_arm64 STREQUAL "1")
            set(_target_arch arm64)
        endif()
    endif()
    if(_target_arch STREQUAL "arm64")
        set(CMAKE_OSX_DEPLOYMENT_TARGET 26.0 CACHE STRING
            "Minimum OS X version to target for deployment (at runtime); newer APIs weak linked. Set to empty string for default value.")
    endif()
endif()

project(FEBioStudio)

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)

set_property(GLOBAL PROPERTY USE_FOLDERS ON)
set_property(GLOBAL PROPERTY AUTOGEN_TARGETS_FOLDER Autogen)

# Set a default build type if none was specified
set(default_build_type "Release")
 
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  message(STATUS "Setting build type to '${default_build_type}' as none was specified.")
  set(CMAKE_BUILD_TYPE "${default_build_type}" CACHE
      STRING "Choose the type of build." FORCE)
  # Set the possible values of build type for cmake-gui
  set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS
    "Debug" "Release" "MinSizeRel" "RelWithDebInfo")
endif()

if(NOT Qt_Root)
    set(Qt_Root "" CACHE PATH "Path to the root Qt directory (e.g. /opt/Qt)")
endif()

if(NOT Qt6_DIR OR NOT CMAKE_PREFIX_PATH)
    if(WIN32)
        find_path(Qt_TEMP Qt6Config.cmake
            PATHS ${Qt_Root}/ ${Qt_Root}/* ${Qt_Root}/*/* C:/Qt/* C:/Qt*/* $ENV{HOME}/Qt/* $ENV{HOME}/*/Qt/* /Qt/* /Qt*/*
            PATH_SUFFIXES "lib/cmake/Qt6" "msvc2022_64/lib/cmake/Qt6"
            DOC "Qt CMake Directory"
            NO_DEFAULT_PATH)
    elseif(APPLE)
        find_path(Qt_TEMP Qt6Config.cmake
            PATHS ${Qt_Root}/ ${Qt_Root}/* ${Qt_Root}/*/* /opt/Qt/* /opt/Qt*/* /usr/local/Qt/* /usr/local/Qt*/*
              $ENV{HOME}/Qt/* $ENV{HOME}/*/Qt/* /Qt/* /Qt*/*
            PATH_SUFFIXES "lib/cmake/Qt6" "clang_64/lib/cmake/Qt6"
            DOC "Qt6 CMake Directory"
            NO_DEFAULT_PATH)
    else()
        find_path(Qt_TEMP Qt6Config.cmake
            PATHS ${Qt_Root}/ ${Qt_Root}/* ${Qt_Root}/*/* /opt/Qt/* /opt/Qt*/* /usr/local/Qt/* /usr/local/Qt*/* 
                $ENV{HOME}/Qt/* $ENV{HOME}/*/Qt6 $ENV{HOME}/*/Qt/* /Qt/* /Qt*/* 
            PATH_SUFFIXES "gcc_64/lib/cmake/Qt6" "lib/cmake/Qt6"
            DOC "Qt CMake Directory"
            NO_DEFAULT_PATH)
    endif()
    
    if(Qt_TEMP)
        set(Qt6_DIR ${Qt_TEMP} CACHE INTERNAL "Path to Qt6 installation prefix.")

        list(APPEND CMAKE_PREFIX_PATH ${Qt_TEMP}/../../..)

        unset(Qt_TEMP CACHE)
    else()
        unset(Qt_TEMP CACHE)
    endif()
    
    if(NOT Qt6_DIR OR NOT CMAKE_PREFIX_PATH)
        message(FATAL_ERROR "Unable to locate Qt6Config.cmake. Please check the value of Qt6_Root and set it to the root directory of your Qt6 installation (e.g. /opt/Qt).")
    endif()
endif()

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

##### Search for library and include directories #####

if(WIN32)
  list(APPEND CMAKE_PREFIX_PATH ${DEPENDENCIES})
endif()

include(FindDependencies.cmake)

#### Check if paths are valid and find libs ####

function(findLib libDir libOut libName)
    # Optional arguments ARGV3-ARVG6 can be used as alernative names for the library
    find_library(TEMP NAMES ${libName} ${ARGV3} ${ARGV4} ${ARGV5} ${ARGV6}
        PATHS ${${libDir}} NO_DEFAULT_PATH)
    
    if(TEMP)
        set(${libOut} ${TEMP} PARENT_SCOPE)
        unset(TEMP CACHE)
    else()
        if(WIN32)
            message(SEND_ERROR "Could not find ${libName}.lib. Check ${libDir}.")
        elseif(APPLE)
            message(SEND_ERROR "Could not find lib${libName}.so, lib${libName}.a, or lib${libName}.dylib Check ${libDir}.")
        else()
            message(SEND_ERROR "Could not find lib${libName}.so, or lib${libName}.a. Check ${libDir}")
        endif()
        unset(TEMP CACHE)
    endif()
endfunction()

if(USE_MMG)
    set(MMG_LIB_NAMES mmg3d mmg2d mmgs)
    foreach(name IN LISTS MMG_LIB_NAMES)
        findLib(MMG_LIB_DIR MMG_LIB ${name})
        list(APPEND MMG_LIBS ${MMG_LIB})
        unset(MMG_LIB)
    endforeach(name)
    
    if(MMG_DBG_LIB_DIR STREQUAL "")
        unset(MMG_DBG_LIBS)
    else()
        foreach(name IN LISTS MMG_LIB_NAMES)
            findLib(MMG_DBG_LIB_DIR MMG_LIB ${name})
            list(APPEND MMG_DBG_LIBS ${MMG_LIB})
            unset(MMG_LIB)
        endforeach(name)    
    endif()
endif()

if(USE_TETGEN)
    findLib(TETGEN_LIB_DIR TETGEN_LIB tet tetgen)
    
    if(TETGEN_DBG_LIB_DIR STREQUAL "")
        unset(TETGEN_DBG_LIB)
    else()
        findLib(TETGEN_DBG_LIB_DIR TETGEN_DBG_LIB tet tetgen)
    endif()
endif()

if(CAD_FEATURES)
    set(NETGEN_LIB_NAMES nglib ngcore)
    
    foreach(name IN LISTS NETGEN_LIB_NAMES)
        findLib(NETGEN_LIB_DIR NETGEN_LIB ${name})
        list(APPEND NETGEN_LIBS ${NETGEN_LIB})
        unset(NETGEN_LIB)
    endforeach(name)
    
    if(NETGEN_DBG_LIB_DIR STREQUAL "")
        unset(NETGEN_DBG_LIBS)
    else()
        foreach(name IN LISTS NETGEN_LIB_NAMES)
            findLib(NETGEN_DBG_LIB_DIR NETGEN_LIB ${name})
            list(APPEND NETGEN_DBG_LIBS ${NETGEN_LIB})
            unset(NETGEN_LIB)
        endforeach(name)    
    endif()

set(USE_NEW_OCC "OFF" CACHE BOOL "Enable or disable OCC libraries < 7.7.0")

if (USE_NEW_OCC)
    set(OCCT_LIB_NAMES TKernel TKGeomBase TKGeomAlgo TKTopAlgo TKPrim TKMesh TKMath TKBRep TKDESTL TKFillet TKBO TKDEIGES TKDESTEP  TKXSBase TKG3d TKLCAF TKVCAF TKOffset TKBool TKShHealing)
else()
    set(OCCT_LIB_NAMES TKernel TKGeomBase TKGeomAlgo TKTopAlgo TKPrim TKMesh TKMath TKBRep TKSTL TKFillet TKBO TKIGES TKSTEP TKSTEPBase TKXSBase TKG3d TKLCAF TKVCAF TKOffset TKBool TKShHealing)
endif()

    foreach(name IN LISTS OCCT_LIB_NAMES)
        findLib(OCCT_LIB_DIR OCCT_LIB ${name})
        list(APPEND OCCT_LIBS ${OCCT_LIB})
        unset(OCCT_LIB)
    endforeach(name)
    
    if(OCCT_DBG_LIB_DIR STREQUAL "")
        unset(OCCT_DBG_LIBS)
    else()
        foreach(name IN LISTS OCCT_LIB_NAMES)
            findLib(OCCT_DBG_LIB_DIR OCCT_LIB ${name})
            list(APPEND OCCT_DBG_LIBS ${OCCT_LIB})
            unset(OCCT_LIB)
        endforeach(name)    
    endif()
    
endif()

if(USE_SSH)
    findLib(SSH_LIB_DIR SSH_LIB ssh)
    
    if(SSH_DBG_LIB_DIR STREQUAL "")
        unset(SSH_DBG_LIB)
    else()
        findLib(SSH_DBG_LIB_DIR SSH_DBG_LIB ssh)
    endif()
    
    findLib(SSL_LIB_DIR CRYPTO_LIB crypto libcrypto)
    list(APPEND SSL_LIBS ${CRYPTO_LIB})
    unset(CRYPTO_LIB)
    
    findLib(SSL_LIB_DIR SSL_LIB ssl libssl)
    list(APPEND SSL_LIBS ${SSL_LIB})
    unset(SSL_LIB)
    
    if(SSL_DBG_LIB_DIR STREQUAL "")
        unset(SSL_DBG_LIBS)
    else()
        findLib(SSL_DBG_LIB_DIR CRYPTO_LIB crypto libcrypto)
        list(APPEND SSL_DBG_LIBS ${CRYPTO_LIB})
        unset(CRYPTO_LIB)
        
        findLib(SSL_DBG_LIB_DIR SSL_LIB ssl libssl)
        list(APPEND SSL_DBG_LIBS ${SSL_LIB})
        unset(SSL_LIB)  
    endif()
endif()

if(MODEL_REPO)
    findLib(LIBZIP_LIB_DIR LIBZIP_LIB zip)
    
    if(LIBZIP_DBG_LIB_DIR STREQUAL "")
        unset(LIBZIP_DBG_LIB)
    else()
        findLib(LIBZIP_DBG_LIB_DIR LIBZIP_DBG_LIB zip)
    endif()
	
    findLib(SQLITE_LIB_DIR SQLITE_LIB sqlite3)
    
    if(SQLITE_DBG_LIB_DIR STREQUAL "")
        unset(SQLITE_DBG_LIB)
    else()
        findLib(SQLITE_DBG_LIB_DIR SQLITE_DBG_LIB sqlite3)
    endif()
endif()

set(USE_NEW_FFMPEG "OFF" CACHE BOOL "Enable or disable FFMPEG libraries < 8.0")

if (USE_NEW_FFMPEG)
   set(USE_FFMPEG "ON")
endif()

if(USE_FFMPEG)
    set(FFMPEG_LIB_NAMES avformat avcodec avutil swresample swscale)
    
    foreach(name IN LISTS FFMPEG_LIB_NAMES)
        findLib(FFMPEG_LIB_DIR FFMPEG_LIB ${name})
        list(APPEND FFMPEG_LIBS ${FFMPEG_LIB})
        unset(FFMPEG_LIB)
    endforeach(name)
    
    if(FFMPEG_DBG_LIB_DIR STREQUAL "")
        unset(FFMPEG_DBG_LIBS)
    else()
        foreach(name IN LISTS FFMPEG_LIB_NAMES)
            findLib(FFMPEG_DBG_LIB_DIR FFMPEG_LIB ${name})
            list(APPEND FFMPEG_DBG_LIBS ${FFMPEG_LIB})
            unset(FFMPEG_LIB)
        endforeach(name)    
    endif()
    
endif()

if(USE_ZLIB)
	if(NOT EXISTS ${ZLIB_LIBRARY_RELEASE})
		message(SEND_ERROR "Could not find ZLIB. Check ZLIB_LIBRARY_RELEASE.")
	endif()
	if(NOT EXISTS ${ZLIB_INCLUDE_DIR}/zlib.h)
		message(SEND_ERROR "Could not find zlib.h. Check ZLIB_INCLUDE_DIR.")
	endif()
endif()

##### Stupid OMP stuff for stupid macOS #####

if(UNIX)
    option(USE_MKL_OMP "Link to MKL OMP instead of System OMP" OFF)
    set(MKL_OMP "" CACHE PATH "Path to the MKL OMP library")
    set(OMP_INC "" CACHE PATH "Path to the OMP include directory")
    mark_as_advanced(USE_MKL_OMP MKL_OMP OMP_INC)
endif()

##### Set appropriate defines and includes #####

if(WIN32)
    add_definitions(-DWIN32 -D_CRT_SECURE_NO_WARNINGS)
    add_compile_options(/MP /openmp)
elseif(APPLE)
    add_definitions(-D__APPLE__)
    # Build for the host CPU (arm64 on Apple silicon, x86_64 on Intel) unless
    # overridden with -DCMAKE_OSX_ARCHITECTURES=..., since the Homebrew
    # dependencies (Qt, etc.) are only installed for the host architecture.
    if(NOT CMAKE_OSX_ARCHITECTURES)
        set(CMAKE_OSX_ARCHITECTURES ${CMAKE_HOST_SYSTEM_PROCESSOR})
    endif()
    # The deployment target is chosen before project() at the top of this file.
    # ci/macOS/Info.plist uses ${FEBIOSTUDIO_MIN_MACOS} for LSMinimumSystemVersion,
    # so the bundle never claims a lower floor than the binaries were built for.
    # CMake older than 4.0 leaves the target empty, meaning the host's version.
    set(FEBIOSTUDIO_MIN_MACOS "${CMAKE_OSX_DEPLOYMENT_TARGET}")
    if(NOT FEBIOSTUDIO_MIN_MACOS)
        execute_process(COMMAND sw_vers -productVersion
            OUTPUT_VARIABLE FEBIOSTUDIO_MIN_MACOS OUTPUT_STRIP_TRAILING_WHITESPACE)
        string(REGEX MATCH "^[0-9]+\\.[0-9]+" FEBIOSTUDIO_MIN_MACOS "${FEBIOSTUDIO_MIN_MACOS}")
    endif()

    set(CMAKE_THREAD_LIBS_INIT "-lpthread")
    set(CMAKE_HAVE_THREADS_LIBRARY 1)
    set(CMAKE_USE_PTHREADS_INIT 1)
    set(THREADS_PREFER_PTHREAD_FLAG ON)
    
    if(${OpenMP_C_FOUND})
        add_compile_options(-Xpreprocessor -fopenmp -w)
    endif()
    add_compile_options(-w)

    # Only meaningful for an x86_64 build. On Apple silicon this ran the test
    # binaries under Rosetta, where a native arm64 build cannot execute.
    if(CMAKE_OSX_ARCHITECTURES STREQUAL "x86_64")
        set(CMAKE_CROSSCOMPILING_EMULATOR arch -x86_64)
    endif()

else()
	add_definitions(-DLINUX)
    add_compile_options(-w -Wall)
    
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -static-libstdc++")
    
    if(${OpenMP_C_FOUND})
        add_compile_options(-fopenmp)
    endif()
    
    set(CMAKE_BUILD_RPATH_USE_LINK_PATH FALSE)
    set(CMAKE_BUILD_RPATH $ORIGIN/../lib/)
endif()

include_directories(.)

if(USE_MMG)
	add_definitions(-DHAS_MMG)
	include_directories(${MMG_INC})
endif()

if(CAD_FEATURES)
	add_definitions(-DHAS_NETGEN)
	include_directories(${NETGEN_INC})
    include_directories(${NETGEN_INC}/include)

	add_definitions(-DHAS_OCC)
	include_directories(${OCCT_INC})
endif()

if(USE_SSH)
	add_definitions(-DHAS_SSH)
	include_directories(${SSH_INC} ${SSL_INC})
endif()

if(USE_FFMPEG)
	add_definitions(-DFFMPEG)
	include_directories(${FFMPEG_INC})
endif()

if (USE_NEW_FFMPEG)
	add_definitions(-DNEW_FFMPEG)
endif()

if(USE_PYTHON)
    add_definitions(-DHAS_PYTHON)
    include_directories(${PYBIND11_INC})
endif()

# Link ZLIB
if(USE_ZLIB)
    add_definitions(-DHAVE_ZLIB)
    include_directories(${ZLIB_INCLUDE_DIR})
endif()

if(USE_ITK)
    add_definitions(-DHAS_ITK)
    include_directories(${SimpleITK_INCLUDE_DIRS})
endif()

##### Find Source Files #####

macro(findHdrSrc name)
	file(GLOB HDR_${name} "${name}/*.h")
	file(GLOB SRC_${name} "${name}/*.cpp")
endmacro()

findHdrSrc(FEBioStudio)

set(FEBIOSTUDIO_LIBS Abaqus Ansys Comsol CUILib FEBio FEMLib FSCore GeomLib GLLib GLWLib RTLib ImageLib LSDyna MeshIO MeshLib MeshTools Nike3D PostGL PostLib XPLTLib FEBioLink FEBioRun FEBioMonitor VTKLib PyLib RHILib)

foreach(name IN LISTS FEBIOSTUDIO_LIBS)
	findHdrSrc(${name})
endforeach(name)

##### Add binaries #####

if(WIN32)
	add_executable(FEBioStudio WIN32 ${HDR_FEBioStudio} ${SRC_FEBioStudio} febiostudio.qrc)
	set_property(TARGET FEBioStudio PROPERTY AUTOGEN_BUILD_DIR ${CMAKE_BINARY_DIR}/CMakeFiles/AutoGen/FEBioStudio_autogen)
    include(set_icon.cmake)
    set_icon(FEBioStudio icons/febiostudio.ico)

elseif(APPLE)
	# set bundle icon
	set(FBS_ICON ${CMAKE_CURRENT_SOURCE_DIR}/icons/FEBioStudio.icns)
	set(MACOSX_BUNDLE_ICON_FILE FEBioStudio.icns)
	set_source_files_properties(${FBS_ICON} PROPERTIES MACOSX_PACKAGE_LOCATION "Resources")
	
	add_executable(FEBioStudio MACOSX_BUNDLE ${FBS_ICON} ${HDR_FEBioStudio} ${SRC_FEBioStudio} febiostudio.qrc)
	set_property(TARGET FEBioStudio PROPERTY AUTOGEN_BUILD_DIR ${CMAKE_BINARY_DIR}/CMakeFiles/AutoGen/FEBioStudio_autogen)
	# Build-tree rpaths: @executable_path/../Frameworks (for a packaged bundle) plus,
	# because BUILD_WITH_INSTALL_RPATH is FALSE and CMAKE_BUILD_RPATH_USE_LINK_PATH
	# defaults to ON, the directories of every linked @rpath library (FEBio, Netgen, ...).
	# This lets an unpackaged Xcode build run in place. package-macos-app.sh strips the
	# absolute entries again before signing, so they never ship.
	set_target_properties(FEBioStudio PROPERTIES
		BUILD_RPATH "@executable_path/../Frameworks"
		INSTALL_RPATH "@executable_path/../Frameworks"
		BUILD_WITH_INSTALL_RPATH FALSE
		MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/ci/MacOS/Info.plist")

else()
	add_executable(FEBioStudio ${HDR_FEBioStudio} ${SRC_FEBioStudio} febiostudio.qrc)
	set_property(TARGET FEBioStudio PROPERTY AUTOGEN_BUILD_DIR ${CMAKE_BINARY_DIR}/CMakeFiles/AutoGen/FEBioStudio_autogen)
endif()

macro(addLib name)
	add_library(${name} ${HDR_${name}} ${SRC_${name}})
	set_property(TARGET ${name} PROPERTY AUTOGEN_BUILD_DIR ${CMAKE_BINARY_DIR}/CMakeFiles/AutoGen/${name}_autogen)
endmacro()

foreach(name IN LISTS FEBIOSTUDIO_LIBS)
	addLib(${name})
endforeach(name)

##### Set dev commit information #####

# Cross platform execute_process
macro(crossExecProcess OUT)
	if(WIN32)
		execute_process(COMMAND cmd.exe /c ${CMD}
			WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
			RESULT_VARIABLE SUCCESS
			OUTPUT_VARIABLE ${OUT}
			OUTPUT_STRIP_TRAILING_WHITESPACE)
	else()
		execute_process(COMMAND ${CMD}
			WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
			RESULT_VARIABLE SUCCESS
			OUTPUT_VARIABLE ${OUT}
			OUTPUT_STRIP_TRAILING_WHITESPACE)
	endif()
endmacro()

# Check for git and give warning if not available
option(SET_DEVCOMMIT "Set the DEVCOMMIT macro with git commit hash" ON)
if(${SET_DEVCOMMIT} AND EXISTS ${CMAKE_SOURCE_DIR}/.git)
    if(WIN32)
        set(CMD where git)
    else()
        set(CMD which git)
    endif()
    crossExecProcess(NULL)

    if(SUCCESS EQUAL 0)
        # Get branch name and check if we're on the master branch
        set(CMD git rev-parse --abbrev-ref HEAD)
        crossExecProcess(BRANCH_NAME)

        string(COMPARE EQUAL ${BRANCH_NAME} "master" ISMASTER)
        
        # Get the commit info and set the DEVCOMMIT macro
        if(SUCCESS EQUAL 0 AND NOT ISMASTER)
            
            set(CMD git rev-parse --short=9 HEAD)
            crossExecProcess(DEVCOMMIT)
            
            if(${SUCCESS} EQUAL 0)
                target_compile_definitions(FEBioStudio PUBLIC "DEVCOMMIT=\"${DEVCOMMIT}\"")
            endif()
        endif()
    else()
        message(WARNING "Could not find git in system PATH. Development version info will not be addded.")
    endif()
endif()

##### Link Libraries #####

# Link the FEBio libraries
target_link_libraries(FEBioStudio FEBio::FEBioXML FEBio::FEBioPlot FEBio::FEAMR)

# Everything needs FECore
foreach(name IN LISTS FEBIOSTUDIO_LIBS)
    target_link_libraries(${name} FEBio::FECore)
endforeach()

target_link_libraries(FEBioLink FEBio::FEBioFluid FEBio::FEBioMech FEBio::FEBioMix)
target_link_libraries(FEBioRun FEBio::FEBioLib FEBio::FEBioFluid FEBio::FEBioMech FEBio::FEBioMix)
target_link_libraries(ImageLib FEBio::FEBioOpt)

# Link the Qt libraries
target_link_libraries(FEBioStudio Qt6::Core Qt6::Widgets Qt6::Gui Qt6::Network Qt6::GuiPrivate)
target_link_libraries(CUILib Qt6::Widgets Qt6::Gui)
target_link_libraries(GLWLib Qt6::Gui Qt6::Widgets)
target_link_libraries(PostGL Qt6::Gui)
target_link_libraries(PostLib Qt6::Gui)
target_link_libraries(RHILib Qt6::Core Qt6::Widgets Qt6::Gui Qt6::GuiPrivate)
target_link_libraries(FSCore Qt6::Core)
target_link_libraries(MeshIO Qt6::Core)
target_link_libraries(MeshTools Qt6::Core)
target_link_libraries(ImageLib Qt6::Core Qt6::Gui)
target_link_libraries(PyLib Qt6::Core Qt6::Gui Qt6::Widgets)
target_link_libraries(FEBioMonitor Qt6::Core Qt6::Widgets Qt6::Gui)

if(QT_6_10)
    target_link_libraries(FEBioStudio Qt6::GuiPrivate)
    target_link_libraries(RHILib Qt6::GuiPrivate)
endif()

if(WIN32)
elseif(APPLE)
    # NOTE: deliberately no macdeployqt here. package-macos-app.sh owns
    # deployment (Qt + non-Qt deps + extra files + signing + dmg), and
    # macdeployqt is not idempotent: deploying at build time populates
    # Contents/Frameworks, which makes the packaging script refuse to run, and
    # a second macdeployqt pass silently produces a broken bundle.
    # Leaving the bundle undeployed also means a build-tree run resolves Qt
    # entirely from Homebrew, so only one copy of Qt is ever loaded.
else()
    target_link_libraries(FEBioStudio -static-libstdc++ -static-libgcc)
	target_link_libraries(FEBioStudio -Wl,--allow-shlib-undefined -Wl,--start-group)
endif()

if(UNIX)
    if(${USE_MKL_OMP})
        target_link_libraries(FEBioStudio ${MKL_OMP})
        target_include_directories(RTLib PRIVATE ${OpenMP_C_INCLUDE_DIRS} ${OMP_INC})
        target_include_directories(GLLib PRIVATE ${OpenMP_C_INCLUDE_DIRS} ${OMP_INC})
    else()
        target_link_libraries(FEBioStudio ${OpenMP_C_LIBRARIES})
        target_include_directories(RTLib PRIVATE ${OpenMP_C_INCLUDE_DIRS} ${OMP_INC})
        target_include_directories(GLLib PRIVATE ${OpenMP_C_INCLUDE_DIRS} ${OMP_INC})
    endif()
endif()

if(USE_MMG)
	target_link_libraries(FEBioStudio optimized ${MMG_LIBS})
    
    if(DEFINED MMG_DBG_LIBS)
        target_link_libraries(FEBioStudio debug ${MMG_DBG_LIBS})
    else()
        target_link_libraries(FEBioStudio debug ${MMG_LIBS})
    endif()
endif()

if(USE_TETGEN)
    target_compile_definitions(MeshTools PRIVATE TETLIBRARY)
    target_include_directories(MeshTools PRIVATE ${TETGEN_INC})

	target_link_libraries(FEBioStudio optimized ${TETGEN_LIB})
    
    if(DEFINED TETGEN_DBG_LIBS)
        target_link_libraries(FEBioStudio debug ${TETGEN_DBG_LIB})
    else()
        target_link_libraries(FEBioStudio debug ${TETGEN_LIB})
    endif()
endif()

if(CAD_FEATURES)
	target_link_libraries(FEBioStudio optimized ${NETGEN_LIBS} Threads::Threads) 	
    if(DEFINED NETGEN_DBG_LIBS)
        target_link_libraries(FEBioStudio debug ${NETGEN_DBG_LIBS})
    else()
        target_link_libraries(FEBioStudio debug ${NETGEN_LIBS})
    endif()

    target_link_libraries(FEBioStudio optimized ${OCCT_LIBS})
    
    if(DEFINED OCCT_DBG_LIBS)
        target_link_libraries(FEBioStudio debug ${OCCT_DBG_LIBS})
    else()
        target_link_libraries(FEBioStudio debug ${OCCT_LIBS})
    endif()
endif()

if(USE_SSH)
	target_link_libraries(FEBioStudio optimized ${SSH_LIB})
    
    if(DEFINED SSH_DBG_LIB)
        target_link_libraries(FEBioStudio debug ${SSH_DBG_LIB})
    else()
        target_link_libraries(FEBioStudio debug ${SSH_LIB})
    endif()
    
    target_link_libraries(FEBioStudio optimized ${SSL_LIBS})
    
    if(DEFINED SSL_DBG_LIBS)
        target_link_libraries(FEBioStudio debug ${SSL_DBG_LIBS})
    else()
        target_link_libraries(FEBioStudio debug ${SSL_LIBS})
    endif()
endif()

if(MODEL_REPO)
    target_compile_definitions(FEBioStudio PUBLIC "MODEL_REPO" "HAS_LIBZIP")
    target_include_directories(FEBioStudio PRIVATE ${LIBZIP_INC} ${SQLITE_INC})

	target_link_libraries(FEBioStudio optimized ${LIBZIP_LIB})
    
    if(DEFINED LIBZIP_DBG_LIB)
        target_link_libraries(FEBioStudio debug ${LIBZIP_DBG_LIB})
    else()
        target_link_libraries(FEBioStudio debug ${LIBZIP_LIB})
    endif()
    
    target_link_libraries(FEBioStudio optimized ${SQLITE_LIB})

    if(DEFINED SQLITE_DBG_LIB)
        target_link_libraries(FEBioStudio debug ${SQLITE_DBG_LIB})
    else()
        target_link_libraries(FEBioStudio debug ${SQLITE_LIB})
    endif()
endif()

if(USE_FFMPEG)
    target_link_libraries(FEBioStudio optimized ${FFMPEG_LIBS})
    
    if(DEFINED FFMPEG_DBG_LIBS)
        target_link_libraries(FEBioStudio debug ${FFMPEG_DBG_LIBS})
    else()
        target_link_libraries(FEBioStudio debug ${FFMPEG_LIBS})
    endif()
endif()

if(USE_ITK)
    target_link_libraries(FEBioStudio ${SimpleITK_LIBRARIES})
endif()

if(USE_ZLIB)
    target_link_libraries(FEBioStudio ${ZLIB_LIBRARY_RELEASE})
endif()

if(USE_PYTHON)
    target_link_libraries(PyLib Python3::Python)
endif()

target_link_libraries(FEBioStudio ${FEBIOSTUDIO_LIBS})

if(WIN32)
    target_link_libraries(FEBioStudio vfw32.lib)
elseif(APPLE)
else()
    target_link_libraries(FEBioStudio -Wl,--end-group)
endif()

set(SHADER_FILES
    RHILib/shaders/color.vert
    RHILib/shaders/color.frag
    RHILib/shaders/lines.vert
    RHILib/shaders/lines.frag
    RHILib/shaders/widelines.vert
    RHILib/shaders/widelines.frag
    RHILib/shaders/point.vert
    RHILib/shaders/point.frag
    RHILib/shaders/overlay.vert
    RHILib/shaders/overlay.frag
    RHILib/shaders/canvas.vert
    RHILib/shaders/canvas.frag
    RHILib/shaders/triad.vert
    RHILib/shaders/triad.frag
    RHILib/shaders/volume.vert
    RHILib/shaders/volume.frag
    RHILib/shaders/grad.vert
    RHILib/shaders/grad.frag
    RHILib/shaders/diffuse.vert
    RHILib/shaders/diffuse.frag
)

# Silence the annoying Qt shader messages
set(_temp_message_level ${CMAKE_MESSAGE_LOG_LEVEL})
set(CMAKE_MESSAGE_LOG_LEVEL WARNING)

qt_add_shaders(FEBioStudio "rhi_shaders"
    FILES ${SHADER_FILES}
)

# Restore the log level from before 
set(CMAKE_MESSAGE_LOG_LEVEL ${_temp_message_level})

option(BUILD_UPDATER "Build updater" OFF)
if(BUILD_UPDATER)
    if(WIN32)
        add_definitions(-DWIN32)
    elseif(APPLE)
        add_definitions(-D__APPLE__)
        set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wno-deprecated-declarations")
    else()
        add_definitions(-DLINUX)

        set(CMAKE_BUILD_RPATH_USE_LINK_PATH FALSE)
        set(CMAKE_BUILD_RPATH $ORIGIN/../lib/)
    endif()

    set(UPDATER_SOURCES Updater/FEBioStudioUpdater.cpp Updater/MainWindow.cpp Updater/ZipThread.cpp
        Updater/getapppath.cpp Updater/FEBioStudioUpdater.qrc Updater/XMLReader.cpp
        Updater/XMLWriter.cpp FEBioStudio/UpdateChecker.cpp FEBioStudio/ServerSettings.cpp 
        FEBioStudio/PluginManager.cpp FEBioStudio/PluginRepoConnectionHandler.cpp
        FEBioStudio/PluginDatabaseHandler.cpp FEBioStudio/DatabaseInterface.cpp FEBioStudio/PluginXML.cpp)

    add_executable(FEBioStudioUpdater ${UPDATER_SOURCES})
    set_property(TARGET FEBioStudioUpdater PROPERTY AUTOGEN_BUILD_DIR ${CMAKE_BINARY_DIR}/CMakeFiles/AutoGen/FEBioStudioUpdater_autogen)

    add_executable(mvUtil "Updater/mvUtil.cpp")
    set_property(TARGET mvUtil PROPERTY AUTOGEN_BUILD_DIR ${CMAKE_BINARY_DIR}/CMakeFiles/AutoGen/mvUtil_autogen)

    if(WIN32)
        SET_TARGET_PROPERTIES(FEBioStudioUpdater PROPERTIES LINK_FLAGS "/MANIFESTUAC:\"level='requireAdministrator' uiAccess='false'\" /SUBSYSTEM:WINDOWS")
        SET_TARGET_PROPERTIES(mvUtil PROPERTIES LINK_FLAGS "/MANIFESTUAC:\"level='requireAdministrator'\"")
        target_link_options(FEBioStudioUpdater PRIVATE "/entry:mainCRTStartup")
    endif()

    target_include_directories(FEBioStudioUpdater PRIVATE "Updater")

    target_compile_definitions(FEBioStudioUpdater PUBLIC "UPDATER")

    target_link_libraries(FEBioStudioUpdater Qt6::Widgets Qt6::Network ${LIBZIP_LIB})
endif()

##### Test Suite #####
option(BUILD_TESTS "Build test suite" OFF)
if(BUILD_TESTS)
    find_package(GTest CONFIG REQUIRED)

    add_executable(fbs-test-suite
        tests/fbs-test-suite.cpp
        tests/primitive_tests.cpp
        tests/multiblock_tests.cpp
        tests/hex2d_split_tests.cpp
    )

    if(NOT WIN32 AND NOT APPLE)
        target_link_libraries(fbs-test-suite PRIVATE -static-libstdc++ -static-libgcc)
        target_link_libraries(fbs-test-suite PRIVATE -Wl,--allow-shlib-undefined -Wl,--start-group)
    endif()

    target_link_libraries(fbs-test-suite
        PRIVATE
        GTest::gtest
        FSCore FEMLib FEBioLink GeomLib GLLib MeshLib MeshTools
        FEBio::FEBioXML FEBio::FEBioPlot FEBio::FEAMR
    )

    if(UNIX)
        if(${USE_MKL_OMP})
            target_link_libraries(fbs-test-suite PRIVATE ${MKL_OMP})
        else()
            target_link_libraries(fbs-test-suite PRIVATE ${OpenMP_C_LIBRARIES})
        endif()
    endif()

    if(USE_MMG)
        target_link_libraries(fbs-test-suite PRIVATE ${MMG_LIBS})
    endif()

    if(USE_TETGEN)
        target_link_libraries(fbs-test-suite PRIVATE ${TETGEN_LIB})
    endif()

    if(CAD_FEATURES)
        target_link_libraries(fbs-test-suite PRIVATE ${NETGEN_LIBS})
        target_link_libraries(fbs-test-suite PRIVATE ${OCCT_LIBS})
    endif()

    if(NOT WIN32 AND NOT APPLE)
        target_link_libraries(fbs-test-suite PRIVATE -Wl,--end-group)
    endif()
endif()
