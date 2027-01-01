find_package(Qt6 REQUIRED COMPONENTS Test)

set(ZFEED_UI_SOURCES
  ${CMAKE_SOURCE_DIR}/app/MainWindow.cpp ${CMAKE_SOURCE_DIR}/app/MainWindow.hpp
  ${CMAKE_SOURCE_DIR}/app/ReadStateDelegate.cpp ${CMAKE_SOURCE_DIR}/app/ReadStateDelegate.hpp
  ${CMAKE_SOURCE_DIR}/app/SafeHtmlView.cpp ${CMAKE_SOURCE_DIR}/app/SafeHtmlView.hpp
  ${CMAKE_SOURCE_DIR}/app/Theme.cpp ${CMAKE_SOURCE_DIR}/app/Theme.hpp
  ${CMAKE_SOURCE_DIR}/app/Updater.cpp ${CMAKE_SOURCE_DIR}/app/Updater.hpp)

function(zfeed_test name)
  add_executable(${name} ${name}.cpp)
  target_link_libraries(${name} PRIVATE zfeed_core Qt6::Test Qt6::Widgets)
  target_include_directories(${name} PRIVATE ${CMAKE_SOURCE_DIR}/app ${CMAKE_CURRENT_SOURCE_DIR})
  target_compile_definitions(${name} PRIVATE ZFEED_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    ZFEED_TEST_VERSION="${PROJECT_VERSION}")
  zfeed_set_warnings(${name})
  add_test(NAME ${name} COMMAND ${name})
  set(base "${CMAKE_CURRENT_BINARY_DIR}/env-${name}")
  file(MAKE_DIRECTORY "${base}/home" "${base}/tmp")
  set_tests_properties(${name} PROPERTIES
    TIMEOUT 120
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;HOME=${base}/home;XDG_DATA_HOME=${base}/home/.local/share;XDG_CONFIG_HOME=${base}/home/.config;TMPDIR=${base}/tmp;ZFEED_NO_STARTUP_NETWORK=1")
endfunction()

zfeed_test(tst_core)
zfeed_test(tst_domains)
zfeed_test(tst_fetch)
zfeed_test(tst_update)
target_sources(tst_update PRIVATE ${CMAKE_SOURCE_DIR}/app/Updater.cpp ${CMAKE_SOURCE_DIR}/app/Updater.hpp
  ${CMAKE_SOURCE_DIR}/app/Theme.cpp ${CMAKE_SOURCE_DIR}/app/Theme.hpp)
zfeed_test(tst_ui)
zfeed_test(tst_article)
target_sources(tst_ui PRIVATE ${ZFEED_UI_SOURCES})
target_sources(tst_article PRIVATE ${ZFEED_UI_SOURCES})
target_compile_definitions(tst_ui PRIVATE ZFEED_BINARY="$<TARGET_FILE:zfeed>")
add_dependencies(tst_ui zfeed)

add_executable(zfeed_screenshots screenshots.cpp ${ZFEED_UI_SOURCES})
target_link_libraries(zfeed_screenshots PRIVATE zfeed_core Qt6::Widgets)
target_include_directories(zfeed_screenshots PRIVATE ${CMAKE_SOURCE_DIR}/app)
zfeed_set_warnings(zfeed_screenshots)

add_test(NAME release_assets COMMAND ${CMAKE_SOURCE_DIR}/scripts/check-release-assets.sh)
set_tests_properties(release_assets PROPERTIES ENVIRONMENT "HOME=${CMAKE_CURRENT_BINARY_DIR}")
qt_add_resources(zfeed_screenshots zfeed_screenshot_icons
  BASE "${CMAKE_SOURCE_DIR}/assets"
  PREFIX "/zfeed"
  FILES "${CMAKE_SOURCE_DIR}/assets/icons/zfeed-icon-256.png")
add_test(NAME package_and_signing COMMAND ${CMAKE_SOURCE_DIR}/scripts/check-package.sh)
set_tests_properties(package_and_signing PROPERTIES TIMEOUT 120)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_test(NAME release_layout COMMAND Python3::Interpreter "${CMAKE_SOURCE_DIR}/scripts/check-release-layout.py")
set_tests_properties(release_layout PROPERTIES TIMEOUT 60)
