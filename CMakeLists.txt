cmake_minimum_required(VERSION 3.14)
project(cpp_http_client VERSION 1.0.0 LANGUAGES CXX)

option(CPP_HTTP_CLIENT_BUILD_TESTS "Build cpp-http-client unit tests" ON)
option(CPP_HTTP_CLIENT_BUILD_EXAMPLES "Build cpp-http-client example programs" ON)

find_package(CURL REQUIRED)

add_library(http_client STATIC
    src/HttpHeaders.cpp
    src/HttpRequest.cpp
    src/HttpResponse.cpp
    src/HttpClient.cpp
)
add_library(cpp_http_client::http_client ALIAS http_client)

target_compile_features(http_client PUBLIC cxx_std_17)
target_include_directories(http_client
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)
target_link_libraries(http_client PRIVATE CURL::libcurl)

if(UNIX AND NOT APPLE)
    find_package(Threads REQUIRED)
    target_link_libraries(http_client PUBLIC Threads::Threads)
endif()

if(MSVC)
    target_compile_options(http_client PRIVATE /W4 /permissive-)
else()
    target_compile_options(http_client PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(CPP_HTTP_CLIENT_BUILD_TESTS)
    include(CTest)

    add_executable(test_http_client tests/test_http_client.cpp)
    target_link_libraries(test_http_client PRIVATE http_client)
    if(WIN32)
        target_link_libraries(test_http_client PRIVATE ws2_32)
    endif()
    if(MSVC)
        target_compile_options(test_http_client PRIVATE /W4 /permissive-)
    else()
        target_compile_options(test_http_client PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME cpp_http_client.unit COMMAND test_http_client)
endif()

if(CPP_HTTP_CLIENT_BUILD_EXAMPLES)
    foreach(example_name get_and_post async_request)
        add_executable(example_${example_name} examples/${example_name}.cpp)
        target_link_libraries(example_${example_name} PRIVATE http_client)
        if(MSVC)
            target_compile_options(example_${example_name} PRIVATE /W4 /permissive-)
        else()
            target_compile_options(example_${example_name} PRIVATE -Wall -Wextra -Wpedantic)
        endif()
    endforeach()
endif()
