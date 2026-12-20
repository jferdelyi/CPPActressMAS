# A folder of the root project, with its policies: a cmake_minimum_required here would reset them for this folder
# (CMP0156: a static core reached twice would be linked twice), which the test structure.boundaries refuses
project(CPPActressMASExamples)

set(CMAKE_CXX_STANDARD 20)

# The compile options of an example
function(apply_compile_options target)
    # Floating point as the C#: no fused multiply-add contraction, in every build type (R4, D82); GCC and Clang only
    if (CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU")
        target_compile_options(${target} PRIVATE -ffp-contract=off)
    endif()
    # Until the examples are rewritten without them (D98): the .NET helpers of the harness (tests/iso/DotNet.hpp), which
    # read the process environment with the helpers of the tests
    target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_LIST_DIR}/tests/iso)
    target_link_libraries(${target} CPPActressMAS::test_support)
    # The warnings of the project, in every configuration (CAM_WARNING_OPTIONS, root CMakeLists.txt)
    target_compile_options(${target} PRIVATE ${CAM_WARNING_OPTIONS})
    # The Release options of the project (root CMakeLists.txt): link-time optimization through CMake, -march=native
    # with CAM_NATIVE_ARCH only
    cam_release_options(${target})
endfunction()

# The compile options of a rewritten example: it sees the core only, without the helpers of the harness
function(apply_example_options target)
    target_compile_options(${target} PRIVATE ${CAM_WARNING_OPTIONS})
    cam_release_options(${target})
endfunction()

# The windows of the examples: raylib 6.2 and raygui 5.0 (zlib licence), built by the project from pinned archives,
# static whatever BUILD_SHARED_LIBS says. Neither project publishes a checksum: each SHA-256 below was computed on the
# GitHub tag archive the day it was pinned (2026-12-19). Under Linux, raylib needs the development packages of X11 and
# OpenGL.
option(CAM_EXAMPLES_GUI "Build the examples that open a window (raylib)" ON)
if (BUILD_EXAMPLES AND CAM_EXAMPLES_GUI)
    include(FetchContent)
    if (POLICY CMP0135)
        cmake_policy(SET CMP0135 NEW)  # timestamps of the extracted archive: time of extraction
    endif()
    FetchContent_Declare(raylib
        URL https://github.com/raysan5/raylib/archive/refs/tags/6.2.tar.gz
        URL_HASH SHA256=df7a13129b1bec9e73a6962efff170beba310ee6eab8f94cd000b7316b4db5ee)
    # A single header, included by the program that draws the controls
    FetchContent_Declare(raygui
        URL https://github.com/raysan5/raygui/archive/refs/tags/5.0.tar.gz
        URL_HASH SHA256=0f194c4a5e837c0930aca0b6315db45d00f76fa0052d841eea94598d390c39d6
        SOURCE_SUBDIR not-added-here)
    # In a function, so that its settings stay there: BUILD_EXAMPLES here means the examples of raylib
    function(fetch_raylib)
        set(BUILD_EXAMPLES OFF)
        set(BUILD_SHARED_LIBS OFF)
        FetchContent_MakeAvailable(raylib raygui)
    endfunction()
    fetch_raylib()
    FetchContent_GetProperties(raylib SOURCE_DIR CAM_RAYLIB_DIR)
    FetchContent_GetProperties(raygui SOURCE_DIR CAM_RAYGUI_DIR)
    # raylib gives the GLFW it embeds as a system header, which clang searches after /usr/local/include: a GLFW
    # installed there would be read instead. raylib includes it between quotes, so its own folder goes first (-iquote).
    target_compile_options(raylib PRIVATE
        "$<$<NOT:$<C_COMPILER_ID:MSVC>>:SHELL:-iquote ${CAM_RAYLIB_DIR}/src/external/glfw/include>")
    # The warnings of a dependency are its own: counted apart, never errors, its headers included as system headers
    set_target_properties(raylib glfw PROPERTIES COMPILE_WARNING_AS_ERROR OFF)
    get_target_property(l_raylib_include raylib INTERFACE_INCLUDE_DIRECTORIES)
    set_target_properties(raylib PROPERTIES INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "${l_raylib_include}")
endif()

# The reference of CAM (docs/Doxyfile.in), whose functions quote these examples: cmake --build --target cam_docs, into
# docs/ of the build folder. Only when Doxygen is found.
find_package(Doxygen QUIET)
if (DOXYGEN_FOUND)
    set(CAM_DOCS_ROOT ${CMAKE_CURRENT_LIST_DIR}/..)
    set(CAM_DOCS_OUTPUT ${CMAKE_BINARY_DIR}/docs)
    configure_file(${CAM_DOCS_ROOT}/docs/Doxyfile.in ${CAM_DOCS_OUTPUT}/Doxyfile @ONLY)
    add_custom_target(cam_docs COMMAND Doxygen::doxygen ${CAM_DOCS_OUTPUT}/Doxyfile
        WORKING_DIRECTORY ${CAM_DOCS_OUTPUT} COMMENT "The reference of CAM, in ${CAM_DOCS_OUTPUT}/html" VERBATIM)
endif()

# The programs (BUILD_EXAMPLES). Without them, the tests of the behaviour of the C# (tests/iso) are built still: they
# need only the core.
if (BUILD_EXAMPLES)
    # The examples, in the order they are read: each shows one idea of CAM (README.md)
    add_executable(Hello ${CMAKE_CURRENT_LIST_DIR}/01-hello/main.cpp)
    target_link_libraries(Hello CPPActressMAS::CPPActressMAS)
    apply_example_options(Hello)

    # A window in the program: the agents of the game of life, and the window that draws them (CAM_EXAMPLES_GUI)
    if (CAM_EXAMPLES_GUI)
        add_executable(GameOfLife ${CMAKE_CURRENT_LIST_DIR}/13-game-of-life/main.cpp
            ${CMAKE_CURRENT_LIST_DIR}/13-game-of-life/GameOfLife.hpp)
        target_link_libraries(GameOfLife CPPActressMAS::CPPActressMAS raylib)
        target_include_directories(GameOfLife SYSTEM PRIVATE ${CAM_RAYGUI_DIR}/src)
        apply_example_options(GameOfLife)
    endif()

    # The ports of the examples of ActressMAS, until each is rewritten above
    add_executable(Exemple2 ${CMAKE_CURRENT_LIST_DIR}/Simples/Exemple2.cpp)
    target_link_libraries(Exemple2 CPPActressMAS::CPPActressMAS)
    apply_compile_options(Exemple2)

    add_executable(Exemple3 ${CMAKE_CURRENT_LIST_DIR}/Simples/Exemple3.cpp)
    target_link_libraries(Exemple3 CPPActressMAS::CPPActressMAS)
    apply_compile_options(Exemple3)

    add_executable(Exemple4 ${CMAKE_CURRENT_LIST_DIR}/Simples/Exemple4.cpp)
    target_link_libraries(Exemple4 CPPActressMAS::CPPActressMAS)
    apply_compile_options(Exemple4)

    add_executable(Exemple5 ${CMAKE_CURRENT_LIST_DIR}/Simples/Exemple5.cpp)
    target_link_libraries(Exemple5 CPPActressMAS::CPPActressMAS)
    apply_compile_options(Exemple5)

    add_executable(MultipleMessages ${CMAKE_CURRENT_LIST_DIR}/Simples/MultipleMessages.cpp)
    target_link_libraries(MultipleMessages CPPActressMAS::CPPActressMAS)
    apply_compile_options(MultipleMessages)

    add_executable(SendingObjects ${CMAKE_CURRENT_LIST_DIR}/Simples/SendingObjects.cpp)
    target_link_libraries(SendingObjects CPPActressMAS::CPPActressMAS)
    apply_compile_options(SendingObjects)

    add_executable(PingPong ${CMAKE_CURRENT_LIST_DIR}/Benchmarks/PingPong.cpp)
    target_link_libraries(PingPong CPPActressMAS::CPPActressMAS)
    apply_compile_options(PingPong)

    add_executable(Skynet ${CMAKE_CURRENT_LIST_DIR}/Benchmarks/Skynet.cpp)
    target_link_libraries(Skynet CPPActressMAS::CPPActressMAS)
    apply_compile_options(Skynet)

    add_executable(NumberGame ${CMAKE_CURRENT_LIST_DIR}/Observables/NumberGame.cpp)
    target_link_libraries(NumberGame CPPActressMAS::CPPActressMAS)
    apply_compile_options(NumberGame)

    add_executable(ColorGame ${CMAKE_CURRENT_LIST_DIR}/Observables/ColorGame.cpp)
    target_link_libraries(ColorGame CPPActressMAS::CPPActressMAS)
    apply_compile_options(ColorGame)

    add_executable(Serialization ${CMAKE_CURRENT_LIST_DIR}/Serialization/Serialization.cpp)
    target_link_libraries(Serialization CPPActressMAS::CPPActressMAS)
    apply_compile_options(Serialization)

    # The network examples connect their environments from a URL (Environment::connect): loopback without
    # argument, a network transport compiled in with a URL in argument.
    add_executable(Mobile ${CMAKE_CURRENT_LIST_DIR}/Mobiles/Mobile.cpp)
    target_link_libraries(Mobile CPPActressMAS_transports)
    apply_compile_options(Mobile)

    add_executable(MobilePingPong ${CMAKE_CURRENT_LIST_DIR}/Mobiles/PingPong.cpp)
    target_link_libraries(MobilePingPong CPPActressMAS_transports)
    apply_compile_options(MobilePingPong)

    add_executable(Reactive ${CMAKE_CURRENT_LIST_DIR}/MAS/Reactive.cpp)
    target_link_libraries(Reactive CPPActressMAS::CPPActressMAS)
    apply_compile_options(Reactive)

    add_executable(MechanismDesign ${CMAKE_CURRENT_LIST_DIR}/MechanismDesign/MechanismDesign.cpp)
    target_link_libraries(MechanismDesign CPPActressMAS::CPPActressMAS)
    apply_compile_options(MechanismDesign)

    add_executable(PrisonerDilemma ${CMAKE_CURRENT_LIST_DIR}/PrisonerDilemma/PrisonerDilemma.cpp)
    target_link_libraries(PrisonerDilemma CPPActressMAS::CPPActressMAS)
    apply_compile_options(PrisonerDilemma)

    add_executable(BDI ${CMAKE_CURRENT_LIST_DIR}/BDI/BDI.cpp)
    target_link_libraries(BDI CPPActressMAS::CPPActressMAS)
    apply_compile_options(BDI)

    add_executable(TransportRoundTrip ${CMAKE_CURRENT_LIST_DIR}/Features/TransportRoundTrip.cpp)
    target_link_libraries(TransportRoundTrip CPPActressMAS_transports)
    apply_compile_options(TransportRoundTrip)

    add_executable(SharedText ${CMAKE_CURRENT_LIST_DIR}/Features/SharedText.cpp)
    target_link_libraries(SharedText CPPActressMAS::CPPActressMAS)
    apply_compile_options(SharedText)

    add_executable(AskReply ${CMAKE_CURRENT_LIST_DIR}/Features/AskReply.cpp)
    target_link_libraries(AskReply CPPActressMAS::CPPActressMAS)
    apply_compile_options(AskReply)

    add_executable(AdminProbe ${CMAKE_CURRENT_LIST_DIR}/Features/AdminProbe.cpp)
    target_link_libraries(AdminProbe CPPActressMAS_transports)
    apply_compile_options(AdminProbe)

    # The host of the toy: wandering agents in four environments, drawn and moved by the window beside it (cam-toy)
    add_executable(Wanderers ${CMAKE_CURRENT_LIST_DIR}/Toy/Wanderers.cpp)
    target_link_libraries(Wanderers CPPActressMAS_transports)
    apply_compile_options(Wanderers)

    # The MQTT adapter, with the client of libmosquitto that plays the stations (the headers and library of the transport)
    if (CAM_ADAPTER_MQTT)
        add_executable(MqttAdapter ${CMAKE_CURRENT_LIST_DIR}/Features/MqttAdapter.cpp)
        target_link_libraries(MqttAdapter CPPActressMAS_mqtt_adapter)
        apply_compile_options(MqttAdapter)
    endif()

    # The REST adapter, with the client of cpp-httplib that plays the stations, the operator and the tool
    if (CAM_ADAPTER_REST)
        add_executable(RestAdapter ${CMAKE_CURRENT_LIST_DIR}/Features/RestAdapter.cpp)
        target_link_libraries(RestAdapter CPPActressMAS_rest_adapter)
        apply_compile_options(RestAdapter)
    endif()
endif()

# The tests of the examples (tests/examples) and of the behaviour of the C# (tests/iso), with the harness of the C#
# (tests/tools/csharp-ref)
if (CAM_BUILD_TESTS)
    add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/tests)
endif()
