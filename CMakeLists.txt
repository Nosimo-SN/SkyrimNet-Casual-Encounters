cmake_minimum_required(VERSION 3.25)

project(
    SNCasual
    VERSION 0.9.0
    DESCRIPTION "SkyrimNet Casual Encounters"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)

# SkyrimNet links the static CRT (/MT); its C++ API passes std::string and
# std::function across the DLL boundary, so match it (see SkyrimNet PublicAPI.h).
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

find_package(CommonLibSSE CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)

set(SNCASUAL_SOURCES
    src/main.cpp
    src/Settings.cpp
    src/Persistence.cpp
    src/Profiles.cpp
    src/Arousal.cpp
    src/Scanner.cpp
    src/Matcher.cpp
    src/Relationships.cpp
    src/SexLabBridge.cpp
    src/SkyrimNet.cpp
    src/Rules.cpp
    src/Core.cpp
    src/ConfigUI.cpp
    src/Hotkeys.cpp
    src/Papyrus.cpp)

# One DLL for SE, AE and VR (CommonLibSSE-NG runtime-portable build, Address Library lookups).
add_commonlibsse_plugin(
    ${PROJECT_NAME}
    NAME "SNCasual"
    AUTHOR "SNCasual"
    USE_ADDRESS_LIBRARY
    SOURCES ${SNCASUAL_SOURCES})

target_precompile_headers(${PROJECT_NAME} PRIVATE src/PCH.h)
target_include_directories(${PROJECT_NAME} PRIVATE src extern)
target_link_libraries(${PROJECT_NAME} PRIVATE nlohmann_json::nlohmann_json)
target_compile_definitions(${PROJECT_NAME} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN SNCASUAL_VERSION_STRING="${PROJECT_VERSION}")

if(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE /W4 /permissive- /Zc:preprocessor /utf-8 /EHsc)
endif()

# Optional: copy the built DLL into a mod folder, e.g.
#   cmake --preset release -DSNCASUAL_DEPLOY_DIR="E:/MyList/mods/SNCasual"
set(SNCASUAL_DEPLOY_DIR "" CACHE PATH "Mod folder to copy SKSE/Plugins/SNCasual.dll into after each build")
if(SNCASUAL_DEPLOY_DIR)
    add_custom_command(
        TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${SNCASUAL_DEPLOY_DIR}/SKSE/Plugins"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:${PROJECT_NAME}>" "${SNCASUAL_DEPLOY_DIR}/SKSE/Plugins/"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_PDB_FILE:${PROJECT_NAME}>" "${SNCASUAL_DEPLOY_DIR}/SKSE/Plugins/"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/Data/Magelight" "${SNCASUAL_DEPLOY_DIR}/Magelight")
endif()
