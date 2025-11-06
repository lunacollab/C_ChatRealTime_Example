cmake_minimum_required(VERSION 3.15)
project(ChatServer)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

if(WIN32)
    set(CMAKE_WINDOWS_EXPORT_ALL_SYMBOLS ON)
endif()

if(CMAKE_TOOLCHAIN_FILE)
    set(CMAKE_FIND_PACKAGE_PREFER_CONFIG ON)
endif()

find_package(libwebsockets CONFIG REQUIRED)
find_package(OpenSSL CONFIG REQUIRED)
find_package(jansson CONFIG REQUIRED)
find_package(Threads REQUIRED)

if(WIN32)
    find_package(unofficial-sqlite3 CONFIG QUIET)
    if(TARGET unofficial::sqlite3::sqlite3)
        message(STATUS "Found sqlite3 from vcpkg")
    else()
        find_library(SQLITE3_LIB sqlite3 PATHS ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/lib)
        if(SQLITE3_LIB)
            message(STATUS "Found sqlite3.lib: ${SQLITE3_LIB}")
        else()
            message(STATUS "sqlite3.lib not found, will link with sqlite3")
            set(SQLITE3_LIB sqlite3)
        endif()
        
        if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/sqlite3.dll")
            message(WARNING "sqlite3.dll not found in project root")
        endif()
    endif()
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(SQLITE3 REQUIRED sqlite3)
endif()

add_executable(${PROJECT_NAME} server.c)

if(TARGET websockets_shared)
    target_link_libraries(${PROJECT_NAME} PRIVATE websockets_shared)
elseif(TARGET websockets_static)
    target_link_libraries(${PROJECT_NAME} PRIVATE websockets_static)
elseif(TARGET libwebsockets::websockets)
    target_include_directories(${PROJECT_NAME} PRIVATE
        $<TARGET_PROPERTY:libwebsockets::websockets,INTERFACE_INCLUDE_DIRECTORIES>
    )
    target_link_libraries(${PROJECT_NAME} PRIVATE libwebsockets::websockets)
endif()

target_link_libraries(${PROJECT_NAME} PRIVATE
    OpenSSL::SSL
    OpenSSL::Crypto
    jansson::jansson
    Threads::Threads
)

if(WIN32)
    if(TARGET unofficial::sqlite3::sqlite3)
        target_link_libraries(${PROJECT_NAME} PRIVATE unofficial::sqlite3::sqlite3)
    elseif(SQLITE3_LIB AND NOT SQLITE3_LIB STREQUAL "sqlite3")
        target_link_libraries(${PROJECT_NAME} PRIVATE ${SQLITE3_LIB})
    else()
        target_link_directories(${PROJECT_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
        target_link_libraries(${PROJECT_NAME} PRIVATE sqlite3)
    endif()
    
    set(BUILD_OUTPUT_DIR $<TARGET_FILE_DIR:${PROJECT_NAME}>)
    
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory ${BUILD_OUTPUT_DIR}
        COMMENT "Creating output directory"
    )
    
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/sqlite3.dll")
        add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/sqlite3.dll"
            "${BUILD_OUTPUT_DIR}/sqlite3.dll"
            COMMENT "Copying sqlite3.dll"
        )
    endif()
    
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/index.html"
        "${BUILD_OUTPUT_DIR}/index.html"
        COMMENT "Copying index.html"
    )
    
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/style.css"
        "${BUILD_OUTPUT_DIR}/style.css"
        COMMENT "Copying style.css"
    )
    
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/app.js"
        "${BUILD_OUTPUT_DIR}/app.js"
        COMMENT "Copying app.js"
    )
    
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/chat.html"
        "${BUILD_OUTPUT_DIR}/chat.html"
        COMMENT "Copying chat.html"
    )
    
    if(CMAKE_TOOLCHAIN_FILE)
        file(GLOB_RECURSE VCPKG_DLLS 
            "${CMAKE_SOURCE_DIR}/vcpkg_installed/*/bin/*.dll"
            "${CMAKE_SOURCE_DIR}/vcpkg_installed/*/debug/bin/*.dll"
        )
        
        if(NOT VCPKG_DLLS)
            get_filename_component(VCPKG_ROOT "${CMAKE_TOOLCHAIN_FILE}" DIRECTORY)
            get_filename_component(VCPKG_ROOT "${VCPKG_ROOT}" DIRECTORY)
            get_filename_component(VCPKG_ROOT "${VCPKG_ROOT}" DIRECTORY)
            
            file(GLOB_RECURSE VCPKG_DLLS 
                "${VCPKG_ROOT}/installed/*/bin/*.dll"
                "${VCPKG_ROOT}/installed/*/debug/bin/*.dll"
            )
        endif()
        
        foreach(DLL ${VCPKG_DLLS})
            get_filename_component(DLL_NAME ${DLL} NAME)
            if(DLL_NAME MATCHES "libwebsockets|mbedtls|mbedx509|mbedcrypto|jansson|sqlite3|pthread|libuv|openssl|zlib")
                add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${DLL}"
                    "${BUILD_OUTPUT_DIR}/${DLL_NAME}"
                    COMMENT "Copying ${DLL_NAME} from vcpkg"
                )
            endif()
        endforeach()
    endif()
    
    set_target_properties(${PROJECT_NAME} PROPERTIES
        WIN32_EXECUTABLE FALSE
    )
    
    if(MSVC)
        set_target_properties(${PROJECT_NAME} PROPERTIES
            LINK_FLAGS "/SUBSYSTEM:CONSOLE"
        )
    endif()
else()
    target_include_directories(${PROJECT_NAME} PRIVATE ${SQLITE3_INCLUDE_DIRS})
    target_link_libraries(${PROJECT_NAME} PRIVATE ${SQLITE3_LIBRARIES})
endif()
