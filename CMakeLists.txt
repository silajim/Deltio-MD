cmake_minimum_required(VERSION 3.24)

if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_CURRENT_BINARY_DIR)
    message(FATAL_ERROR "Configure Deltio MD in a separate build directory.")
endif()

project(deltio-md VERSION 0.1.0 LANGUAGES C CXX)

if(WIN32 AND NOT MSVC)
    message(FATAL_ERROR "Deltio MD requires an MSVC-compatible toolchain on Windows.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(CTest)
include(GNUInstallDirs)
option(MDEDIT_BUNDLE_HIGHLIGHTER "Build the pinned KDE highlighter for release packages" OFF)

set(mdedit_dependency_sources "${PROJECT_SOURCE_DIR}/deps")
set(mdedit_dependency_build "${PROJECT_BINARY_DIR}/deps")
set(cmark_gfm_source "${mdedit_dependency_sources}/cmark-gfm")

function(mdedit_require_dependency path)
    if(NOT EXISTS "${mdedit_dependency_sources}/${path}")
        message(FATAL_ERROR
            "Missing dependency file deps/${path}. "
            "Run 'git submodule update --init --recursive' from the repository root.")
    endif()
endfunction()

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui)
get_target_property(qt_core_type Qt6::Core TYPE)
if(NOT qt_core_type STREQUAL "SHARED_LIBRARY")
    message(FATAL_ERROR "Deltio MD requires a shared Qt build")
endif()

function(mdedit_add_cmark)
    mdedit_require_dependency(cmark-gfm/CMakeLists.txt)
    set(CMARK_TESTS OFF CACHE BOOL "Build cmark-gfm tests")
    set(CMARK_SHARED OFF CACHE BOOL "Build shared cmark-gfm libraries")
    set(CMARK_STATIC ON CACHE BOOL "Build static cmark-gfm libraries")
    # cmark-gfm 0.29 declares CMake 3.0 compatibility, which CMake 4 removed.
    set(CMAKE_POLICY_VERSION_MINIMUM 3.10)
    set(cmark_gfm_build "${mdedit_dependency_build}/cmark-gfm")
    add_subdirectory("${cmark_gfm_source}" "${cmark_gfm_build}" EXCLUDE_FROM_ALL)

    add_library(mdedit_cmark INTERFACE)
    target_include_directories(mdedit_cmark SYSTEM INTERFACE
        "${cmark_gfm_source}/src"
        "${cmark_gfm_source}/extensions"
        "${cmark_gfm_build}/src"
        "${cmark_gfm_build}/extensions"
    )
    target_compile_definitions(mdedit_cmark INTERFACE
        CMARK_GFM_STATIC_DEFINE
        CMARK_GFM_EXTENSIONS_STATIC_DEFINE
    )
    target_link_libraries(mdedit_cmark INTERFACE
        libcmark-gfm-extensions_static
        libcmark-gfm_static
    )
endfunction()

function(mdedit_strict_warnings target)
    set_target_properties(${target} PROPERTIES COMPILE_WARNING_AS_ERROR ON)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /utf-8)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endfunction()

function(mdedit_find_highlighter)
    if(NOT MDEDIT_BUNDLE_HIGHLIGHTER)
        find_package(KF6SyntaxHighlighting 6.14 QUIET CONFIG)
        if(TARGET KF6::SyntaxHighlighting)
            return()
        endif()
    endif()

    mdedit_require_dependency(ecm/ECMConfig.cmake.in)
    mdedit_require_dependency(ksyntaxhighlighting/CMakeLists.txt)
    # ECM supplies build macros only. Stage its package config without installing anything.
    set(ecm_source "${mdedit_dependency_sources}/ecm")
    set(ecm_build "${mdedit_dependency_build}/ecm")
    include(CMakePackageConfigHelpers)
    set(FIND_MODULES_INSTALL_DIR "${ecm_source}/find-modules")
    set(KDE_MODULES_INSTALL_DIR "${ecm_source}/kde-modules")
    set(MODULES_INSTALL_DIR "${ecm_source}/modules")
    configure_package_config_file("${ecm_source}/ECMConfig.cmake.in"
        "${ecm_build}/ECMConfig.cmake"
        INSTALL_DESTINATION "${ecm_build}"
        PATH_VARS FIND_MODULES_INSTALL_DIR KDE_MODULES_INSTALL_DIR MODULES_INSTALL_DIR
    )
    write_basic_package_version_file("${ecm_build}/ECMConfigVersion.cmake"
        VERSION 6.14.0 COMPATIBILITY AnyNewerVersion ARCH_INDEPENDENT
    )
    set(ECM_DIR "${ecm_build}")

    if(WIN32 AND NOT PERL_EXECUTABLE)
        find_package(Git QUIET)
        if(GIT_FOUND)
            get_filename_component(git_bin "${GIT_EXECUTABLE}" DIRECTORY)
            find_program(PERL_EXECUTABLE perl HINTS "${git_bin}/../usr/bin")
        endif()
    endif()
    set(BUILD_TESTING OFF)
    # Keep the scoped option when KDE's build initializes its shared-library cache entry.
    set(CMAKE_POLICY_DEFAULT_CMP0126 NEW)
    set(BUILD_SHARED_LIBS OFF)
    set(NO_STANDARD_PATHS ON)
    set(CMAKE_DISABLE_FIND_PACKAGE_Qt6Quick ON)
    set(CMAKE_DISABLE_FIND_PACKAGE_Qt6Widgets ON)
    set(CMAKE_DISABLE_FIND_PACKAGE_Qt6PrintSupport ON)
    # ECM would generate .clang-format in the submodule's source directory.
    set(KDE_CLANG_FORMAT_EXECUTABLE OFF)
    set(ksyntaxhighlighting_source "${mdedit_dependency_sources}/ksyntaxhighlighting")
    set(ksyntaxhighlighting_build "${mdedit_dependency_build}/ksyntaxhighlighting")
    add_subdirectory("${ksyntaxhighlighting_source}" "${ksyntaxhighlighting_build}" EXCLUDE_FROM_ALL)
    add_library(KF6::SyntaxHighlighting ALIAS KF6SyntaxHighlighting)
    set(mdedit_highlighter_licenses "${ksyntaxhighlighting_source}/LICENSES" PARENT_SCOPE)

    if(WIN32 AND NOT CMAKE_CROSSCOMPILING)
        # KDE runs its indexer during the build. Give it Qt's runtime alongside the executable.
        set(indexer_bin "${ksyntaxhighlighting_build}/indexer-bin/$<CONFIG>")
        set_target_properties(katehighlightingindexer PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${indexer_bin}")
        add_custom_target(mdedit_highlighting_indexer_runtime
            COMMAND ${CMAKE_COMMAND} -E make_directory "${indexer_bin}"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:Qt6::Core>"
                "${indexer_bin}"
        )
        add_dependencies(katehighlightingindexer mdedit_highlighting_indexer_runtime)
    endif()
endfunction()

mdedit_add_cmark()
mdedit_find_highlighter()
find_package(Qt6 6.8 REQUIRED COMPONENTS Quick QuickControls2 PrintSupport)
qt_standard_project_setup(REQUIRES 6.8)
if(BUILD_TESTING)
    find_package(Qt6 6.8 REQUIRED COMPONENTS Test)
endif()

add_library(mdedit_core STATIC
    src/core/Commands.cpp
    src/core/Commands.h
    src/core/DisplayMapper.cpp
    src/core/DisplayMapper.h
    src/core/DocumentIO.cpp
    src/core/DocumentIO.h
    src/core/MarkdownParser.cpp
    src/core/MarkdownParser.h
    src/core/SourcePositionMap.cpp
    src/core/SourcePositionMap.h
    src/core/SyntaxMap.h
)
target_include_directories(mdedit_core PUBLIC src/core)
target_link_libraries(mdedit_core PUBLIC Qt6::Core PRIVATE mdedit_cmark)
mdedit_strict_warnings(mdedit_core)

set(mdedit_layout_sources
    "${PROJECT_SOURCE_DIR}/src/editor/BlockLayoutCache.cpp"
    "${PROJECT_SOURCE_DIR}/src/editor/BlockLayoutCache.h"
    "${PROJECT_SOURCE_DIR}/src/editor/CodeHighlighting.cpp"
    "${PROJECT_SOURCE_DIR}/src/editor/CodeHighlighting.h"
)

# Qt scans each target's source directory for QML imports.
add_subdirectory(src/app)

set(license_dir "${CMAKE_INSTALL_DATADIR}/deltio-md/licenses")
if(APPLE)
    set(license_dir "deltio-md.app/Contents/Resources/licenses")
endif()
string(REGEX MATCH "^6\\.([0-9]+)" qt_minor_match "${Qt6_VERSION}")
set(MDEDIT_QT_MINOR "${CMAKE_MATCH_1}")
configure_file(packaging/third-party.md.in "${PROJECT_BINARY_DIR}/third-party.md" @ONLY)
install(FILES LICENSE "${PROJECT_BINARY_DIR}/third-party.md" DESTINATION "${license_dir}")
install(FILES packaging/licenses/LGPL-3.0-only.txt packaging/licenses/GPL-3.0-only.txt
    DESTINATION "${license_dir}/qt")
install(FILES "${cmark_gfm_source}/COPYING" DESTINATION "${license_dir}" RENAME cmark-gfm.txt)
if(mdedit_highlighter_licenses)
    install(DIRECTORY "${mdedit_highlighter_licenses}/" DESTINATION "${license_dir}/ksyntaxhighlighting")
endif()
if(UNIX AND NOT APPLE)
    install(FILES packaging/org.mdedit.mdedit.desktop DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
    install(FILES packaging/org.mdedit.mdedit.metainfo.xml DESTINATION "${CMAKE_INSTALL_DATADIR}/metainfo")
    install(FILES packaging/org.mdedit.mdedit.svg
        DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps")
endif()

set(CPACK_PACKAGE_EXECUTABLES deltio-md "Deltio MD")
set(CPACK_RESOURCE_FILE_LICENSE "${PROJECT_SOURCE_DIR}/LICENSE")
if(WIN32)
    set(CPACK_GENERATOR NSIS)
    set(CPACK_NSIS_EXECUTABLES_DIRECTORY "${CMAKE_INSTALL_BINDIR}")
    set(CPACK_NSIS_PACKAGE_NAME "Deltio MD ${PROJECT_VERSION}")
    set(CPACK_NSIS_DISPLAY_NAME "${CPACK_NSIS_PACKAGE_NAME}")
    set(CPACK_PACKAGE_INSTALL_DIRECTORY "Deltio MD")
    # Let NSIS detect the old installer and offer to uninstall it before upgrading.
    set(CPACK_PACKAGE_INSTALL_REGISTRY_KEY "mdedit 0.1.0")
    set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)
elseif(APPLE)
    set(CPACK_GENERATOR DragNDrop)
    set(CPACK_DMG_VOLUME_NAME "Deltio MD")
endif()
include(CPack)

if(BUILD_TESTING)
    # Test fixtures only. cmark-gfm's bundled spec covers GFM 0.29.
    mdedit_require_dependency(commonmark-spec/spec.txt)

    qt_add_executable(tst_sourcepositionmap tests/tst_sourcepositionmap.cpp)
    target_link_libraries(tst_sourcepositionmap PRIVATE mdedit_core mdedit_cmark Qt6::Test)
    mdedit_strict_warnings(tst_sourcepositionmap)

    qt_add_executable(tst_commands tests/tst_commands.cpp)
    target_link_libraries(tst_commands PRIVATE mdedit_core Qt6::Test)
    mdedit_strict_warnings(tst_commands)

    qt_add_executable(tst_markdown tests/tst_markdown.cpp ${mdedit_layout_sources})
    target_include_directories(tst_markdown PRIVATE src/editor)
    target_link_libraries(tst_markdown PRIVATE mdedit_core Qt6::Gui Qt6::Test KF6::SyntaxHighlighting)
    target_compile_definitions(tst_markdown PRIVATE
        "COMMONMARK_SPEC=\"${mdedit_dependency_sources}/commonmark-spec/spec.txt\""
        "GFM_SPEC=\"${cmark_gfm_source}/test/spec.txt\""
        "GFM_EXTENSIONS=\"${cmark_gfm_source}/test/extensions.txt\""
        "MDEDIT_DEMO=\"${PROJECT_SOURCE_DIR}/testdata/m1-demo.md\""
    )
    mdedit_strict_warnings(tst_markdown)

    add_test(NAME sourcepositionmap COMMAND tst_sourcepositionmap)
    add_test(NAME markdown COMMAND tst_markdown)
    add_test(NAME commands COMMAND tst_commands)
    add_test(NAME editor COMMAND tst_editor)
    add_test(NAME app_smoke COMMAND deltio-md --smoke-test "${PROJECT_SOURCE_DIR}/testdata/m4-demo.md")
    set_tests_properties(markdown editor app_smoke PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QUICK_BACKEND=software"
    )
    set_tests_properties(app_smoke PROPERTIES
        TIMEOUT 15
    )
    if(WIN32)
        set_tests_properties(sourcepositionmap markdown commands editor app_smoke PROPERTIES
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
        )
        if(DEFINED ENV{SystemRoot})
            set_property(TEST markdown editor app_smoke APPEND PROPERTY
                ENVIRONMENT "QT_QPA_FONTDIR=$ENV{SystemRoot}/Fonts"
            )
        endif()
    endif()
endif()
