cmake_minimum_required(VERSION 3.22)
project(CirnetDashboard LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
option(CIRNET_DASHBOARD_CI_DISCOVERY "Skip native tests when the runner has no compatible Qt" OFF)
set(CIRNET_DASHBOARD_QT_AVAILABLE OFF CACHE INTERNAL "Qt Dashboard dependencies discovered")
if(CIRNET_DASHBOARD_CI_DISCOVERY)
    find_package(Qt6 6.5 QUIET COMPONENTS Widgets Test Concurrent)
    if(NOT Qt6_FOUND)
        message(STATUS "Qt Dashboard native tests unavailable. Provide Qt 6.5+ Widgets and Test.")
        return()
    endif()
else()
    find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Concurrent)
endif()
set(CIRNET_DASHBOARD_QT_AVAILABLE ON CACHE INTERNAL "Qt Dashboard dependencies discovered")

add_library(cirnet_dashboard STATIC
    dashboard_tools.cpp dashboard_environment.cpp dashboard_product_profiles.cpp
    core_client.cpp dashboard_process.cpp dashboard.cpp dashboard_activity.cpp dashboard_pages.cpp dashboard_overview.cpp dashboard_registry.cpp
    dashboard_settings.cpp dashboard_preferences.cpp dashboard_color_picker.cpp dashboard_status.cpp dashboard_workflow.cpp dashboard_search.cpp
    dashboard_columns.cpp dashboard_typography.cpp dashboard_telemetry.cpp dashboard_revision_picker.cpp)
target_sources(cirnet_dashboard PRIVATE dashboard_settings.h)
qt_add_resources(cirnet_dashboard "dashboard_glyphs"
    PREFIX "/cirnet"
    FILES
        icons/chevron-light.svg icons/chevron-dark.svg
        icons/chevron-up-light.svg icons/chevron-up-dark.svg
        icons/chevron-left-light.svg icons/chevron-left-dark.svg
        icons/chevron-right-light.svg icons/chevron-right-dark.svg
        icons/check-light.svg icons/check-dark.svg)
set(environment_profile "${CMAKE_CURRENT_SOURCE_DIR}/../profiles/default/environment-tools.json")
set_source_files_properties("${environment_profile}" PROPERTIES QT_RESOURCE_ALIAS "environment-tools.json")
qt_add_resources(cirnet_dashboard "environment_profile"
    PREFIX "/cirnet"
    FILES "${environment_profile}")
target_include_directories(cirnet_dashboard PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(cirnet_dashboard PUBLIC Qt6::Widgets PRIVATE Qt6::Concurrent)
if(MSVC)
    target_compile_options(cirnet_dashboard PUBLIC /utf-8)
endif()

add_executable(cirnet-dashboard WIN32 main.cpp)
target_link_libraries(cirnet-dashboard PRIVATE cirnet_dashboard)
target_compile_definitions(cirnet-dashboard PRIVATE CIRNET_DASHBOARD_SOURCE="${CMAKE_CURRENT_SOURCE_DIR}/..")

include(CTest)
if(BUILD_TESTING)
    find_package(Qt6 6.5 REQUIRED COMPONENTS Test)
    add_executable(dashboard_ipc_fixture tests/ipc_fixture.cpp)
    target_link_libraries(dashboard_ipc_fixture PRIVATE Qt6::Core)
    add_executable(dashboard_test tests/dashboard_test.cpp)
    target_link_libraries(dashboard_test PRIVATE cirnet_dashboard Qt6::Test)
    add_dependencies(dashboard_test dashboard_ipc_fixture)
    add_executable(dashboard_appearance_test tests/appearance_test.cpp)
    target_link_libraries(dashboard_appearance_test PRIVATE cirnet_dashboard Qt6::Test)
    add_executable(dashboard_preferences_test tests/preferences_test.cpp)
    target_link_libraries(dashboard_preferences_test PRIVATE cirnet_dashboard Qt6::Test)
    target_compile_definitions(dashboard_preferences_test PRIVATE CIRNET_DASHBOARD_TEST_SOURCE="${CMAKE_CURRENT_SOURCE_DIR}")
    add_executable(dashboard_support_test tests/dashboard_support_test.cpp)
    target_link_libraries(dashboard_support_test PRIVATE cirnet_dashboard Qt6::Test)
    add_test(NAME dashboard-appearance COMMAND dashboard_appearance_test)
    add_test(NAME dashboard-preferences COMMAND dashboard_preferences_test)
    # The Storage lifecycle exercises multiple fresh PowerShell and Git processes.
    set_tests_properties(dashboard-preferences PROPERTIES TIMEOUT 180)
    add_test(NAME dashboard-storage-loading COMMAND dashboard_test storageLoadingStates storagePreflightDeadline)
    add_test(NAME dashboard-table-ux COMMAND dashboard_test adaptiveColumnWidths sharedColumnResizing styledColumnResizing incrementalTableRows)
    add_test(NAME dashboard-localized-text COMMAND dashboard_test localizedTextLayout progressActivity checkpointWorkspace checkpointExpiry)
    add_test(NAME dashboard-reference-library COMMAND dashboard_test referenceLibrary)
    set_tests_properties(dashboard-reference-library PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 45)
    add_test(NAME dashboard-concurrent-runs COMMAND dashboard_test concurrentVerificationWorkspaces)
    add_test(NAME dashboard-telemetry COMMAND dashboard_test telemetryCharts popupAndSingleObservationTheme)
    add_test(NAME dashboard-benchmark-layout COMMAND dashboard_test benchmarkWorkspaceLayout)
    set_tests_properties(dashboard-telemetry dashboard-benchmark-layout PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 40)
    add_test(NAME dashboard-testing-layout COMMAND dashboard_test testingListAndDetail)
    add_test(NAME dashboard-repository-registry COMMAND dashboard_test repositoryRegistry)
    add_test(NAME dashboard-toolchains-revision COMMAND dashboard_test toolsWorkspaceLayout managedToolchainsRevision)
    set_tests_properties(dashboard-toolchains-revision PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)
    add_test(NAME dashboard-planning-tree COMMAND dashboard_test planningToolbar planningTree)
    add_test(NAME dashboard-revision-picker COMMAND dashboard_test revisionPickerHistory verificationConfigurationChoices)
    set_tests_properties(dashboard-repository-registry dashboard-revision-picker PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)
    set_tests_properties(dashboard-planning-tree PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 30)
    add_test(NAME dashboard-operational-controls COMMAND dashboard_test operationalControls)
    add_test(NAME dashboard-overview-projection COMMAND dashboard_test developmentOverview developmentOverviewProjection developmentOverviewRepositoryScope)
    add_test(NAME dashboard-ui-ipc COMMAND dashboard_test backendFailures supersededRequest navigationAndFiltering failedSectionClearsCounts homeDoesNotReuseFailedEvidence workspaceSettingsAndResize backgroundPreloadAndRefresh shellAndMonitoring loadingIndicatorTracksOperations boundedProcessQueue responsiveWhileBackendBusy)
    set_tests_properties(dashboard-overview-projection dashboard-operational-controls dashboard-ui-ipc dashboard-appearance dashboard-storage-loading dashboard-table-ux dashboard-localized-text dashboard-concurrent-runs dashboard-testing-layout PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 40)
    if(WIN32)
        set_tests_properties(dashboard-repository-registry dashboard-revision-picker dashboard-toolchains-revision PROPERTIES ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
        set_tests_properties(dashboard-planning-tree PROPERTIES ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
        set_tests_properties(dashboard-overview-projection dashboard-operational-controls dashboard-ui-ipc dashboard-appearance dashboard-preferences dashboard-storage-loading dashboard-table-ux dashboard-localized-text dashboard-concurrent-runs dashboard-testing-layout dashboard-telemetry dashboard-benchmark-layout PROPERTIES ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
        # Qt's offscreen backend needs actual fonts for the bilingual width assertions.
        set_tests_properties(dashboard-reference-library PROPERTIES ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
        set_property(TEST dashboard-localized-text dashboard-reference-library dashboard-testing-layout dashboard-planning-tree dashboard-toolchains-revision
            APPEND PROPERTY ENVIRONMENT "QT_QPA_FONTDIR=$ENV{WINDIR}/Fonts")
    endif()
endif()
