cmake_minimum_required(VERSION 3.19)
project(Mes_For_Q LANGUAGES CXX)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Network Sql Test Widgets)

qt_standard_project_setup()

include(FetchContent)
FetchContent_Declare(
    QXlsx
    GIT_REPOSITORY https://github.com/QtExcel/QXlsx.git
    # Reuse the validated revision without fetching if it is already cached.
    GIT_TAG 93f9864a19e4badd8c1bc5c9bd1a66e34682b759
    SOURCE_SUBDIR QXlsx
)
FetchContent_MakeAvailable(QXlsx)

set(MES_CORE_SOURCES
    mes/mes_types.cpp
    mes/md5_signer.cpp
    mes/mes_logger.cpp
    mes/mes_api_service.cpp
    mes/test_value_input.cpp
    mes/result_table_builder.cpp
    mes/xlsx_exporter.cpp
    mes/mes_batch_types.cpp
    mes/mes_batch_result_builder.cpp
    mes/mes_batch_runner.cpp
    mes/route_filter.cpp
    mes/preset_text_parser.cpp
    mes/preset_repository.cpp
    mes/cross_station_result_builder.cpp
    mes/cross_station_runner.cpp
    mes/batch_cross_station_runner.cpp
    mes/cross_station_profile.cpp
    mes/file_association_win.cpp
    ui/batch_query_page.cpp
    ui/mes_batch_table_model.cpp
    ui/mes_shell_widget.cpp
    ui/preset_library_page.cpp
    ui/preset_import_dialog.cpp
    ui/cross_station_import_dialog.cpp
    ui/cross_station_page.cpp
    ui/batch_cross_station_page.cpp
)

set(MES_CORE_HEADERS
    mes/mes_types.h
    mes/md5_signer.h
    mes/mes_logger.h
    mes/mes_api_service.h
    mes/test_value_input.h
    mes/result_table_builder.h
    mes/xlsx_exporter.h
    mes/mes_batch_types.h
    mes/mes_batch_result_builder.h
    mes/mes_batch_runner.h
    mes/route_filter.h
    mes/preset_models.h
    mes/preset_text_parser.h
    mes/preset_repository.h
    mes/cross_station_types.h
    mes/cross_station_result_builder.h
    mes/cross_station_runner.h
    mes/batch_cross_station_runner.h
    mes/cross_station_profile.h
    mes/file_association_win.h
    ui/batch_query_page.h
    ui/mes_batch_table_model.h
    ui/mes_shell_widget.h
    ui/preset_library_page.h
    ui/preset_import_dialog.h
    ui/cross_station_import_dialog.h
    ui/cross_station_page.h
    ui/batch_cross_station_page.h
)

add_library(mes_core STATIC ${MES_CORE_SOURCES} ${MES_CORE_HEADERS})

target_link_libraries(mes_core
    PUBLIC
        Qt::Core
        Qt::Network
        Qt::Sql
        Qt::Widgets
        QXlsx::QXlsx
)

target_include_directories(mes_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/mes
        ${CMAKE_CURRENT_SOURCE_DIR}/ui
)

option(MES_FOR_Q_BUILD_APP "Build Mes_For_Q standalone executable" ON)

if(MES_FOR_Q_BUILD_APP)
qt_add_executable(Mes_For_Q
    WIN32 MACOSX_BUNDLE
    main.cpp
    mainwindow.cpp
    mainwindow.h
    app.qrc
    mes/file_association_win.cpp
    mes/file_association_win.h
)

if(WIN32)
    target_sources(Mes_For_Q PRIVATE app.rc)
endif()

target_link_libraries(Mes_For_Q PRIVATE mes_core)

enable_testing()
qt_add_executable(Mes_For_Q_Tests
    tests/test_main.cpp
    tests/test_batch_cross_station.cpp
    mes/md5_signer.cpp
    mes/mes_api_service.cpp
    mes/test_value_input.cpp
    mes/mes_types.cpp
    mes/result_table_builder.cpp
    mes/xlsx_exporter.cpp
    mes/mes_batch_types.cpp
    mes/mes_batch_result_builder.cpp
    mes/mes_batch_runner.cpp
    mes/route_filter.cpp
    mes/preset_text_parser.cpp
    mes/preset_repository.cpp
    mes/cross_station_result_builder.cpp
    mes/cross_station_runner.cpp
    mes/batch_cross_station_runner.cpp
    mes/cross_station_profile.cpp
)
target_link_libraries(Mes_For_Q_Tests PRIVATE Qt::Core Qt::Network Qt::Sql Qt::Test QXlsx::QXlsx)
target_include_directories(Mes_For_Q_Tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/mes
)
target_sources(Mes_For_Q_Tests PRIVATE tests/test_mes_api.cpp)
set_source_files_properties(tests/test_mes_api.cpp PROPERTIES HEADER_FILE_ONLY TRUE)
add_test(NAME Mes_For_Q_Tests COMMAND Mes_For_Q_Tests)
endif()

if(MES_FOR_Q_BUILD_APP)
install(TARGETS Mes_For_Q mes_core
    BUNDLE DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
)

qt_generate_deploy_app_script(
    TARGET Mes_For_Q
    OUTPUT_SCRIPT deploy_script
    NO_UNSUPPORTED_PLATFORM_ERROR
)
install(SCRIPT ${deploy_script})
endif()
