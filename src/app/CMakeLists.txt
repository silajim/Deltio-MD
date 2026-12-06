set(mdedit_editor_sources
    ${mdedit_layout_sources}
    ../editor/EditorAccessibility.cpp
    ../editor/EditorFiles.cpp
    ../editor/EditorInput.cpp
    ../editor/EditorPrint.cpp
    ../editor/EditorSearch.cpp
    ../editor/EditorTable.cpp
    ../editor/ImagePreviewLoader.cpp ../editor/ImagePreviewLoader.h
    ../editor/MarkdownEditor.cpp ../editor/MarkdownEditor.h
)
set(mdedit_qml_files qml/Main.qml qml/FormattingToolbar.qml qml/FindBar.qml)
foreach(qml_file IN LISTS mdedit_qml_files)
    get_filename_component(qml_name "${qml_file}" NAME)
    set_source_files_properties("${qml_file}" PROPERTIES QT_RESOURCE_ALIAS "${qml_name}")
endforeach()

qt_add_executable(deltio-md WIN32 MACOSX_BUNDLE main.cpp)
set_target_properties(deltio-md PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}"
    MACOSX_BUNDLE_GUI_IDENTIFIER org.mdedit.mdedit
    MACOSX_BUNDLE_BUNDLE_NAME "Deltio MD"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
)
qt_add_qml_module(deltio-md
    URI MdEdit
    OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/MdEdit"
    SOURCES ${mdedit_editor_sources}
    QML_FILES ${mdedit_qml_files}
)
target_include_directories(deltio-md PRIVATE ../editor)
target_link_libraries(deltio-md PRIVATE mdedit_core Qt6::Gui Qt6::Quick Qt6::QuickControls2
    Qt6::PrintSupport KF6::SyntaxHighlighting)
mdedit_strict_warnings(deltio-md)
if(MSVC)
    # MSVC can diagnose unreachable code in Qt templates instantiated by generated QML C++.
    set_target_properties(deltio-md PROPERTIES QT_QMLCACHEGEN_ARGUMENTS "--only-bytecode")
endif()

install(TARGETS deltio-md BUNDLE DESTINATION . RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
if(WIN32 OR APPLE)
    set(deploy_options)
    if(MSVC)
        include(InstallRequiredSystemLibraries)
        list(APPEND deploy_options NO_COMPILER_RUNTIME)
    endif()
    qt_generate_deploy_qml_app_script(TARGET deltio-md OUTPUT_SCRIPT deltio_md_deploy_script ${deploy_options})
    install(SCRIPT "${deltio_md_deploy_script}")
endif()

if(BUILD_TESTING)
    qt_add_executable(tst_editor "${PROJECT_SOURCE_DIR}/tests/tst_editor.cpp" ${mdedit_editor_sources})
    set_target_properties(tst_editor PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")
    qt_add_resources(tst_editor test_shell PREFIX /test BASE qml FILES ${mdedit_qml_files})
    target_include_directories(tst_editor PRIVATE ../editor)
    target_link_libraries(tst_editor PRIVATE mdedit_core Qt6::Quick Qt6::Test Qt6::PrintSupport
        KF6::SyntaxHighlighting)
    mdedit_strict_warnings(tst_editor)
endif()
