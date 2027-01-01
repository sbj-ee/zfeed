add_executable(zfeed
  main.cpp
  MainWindow.cpp
  MainWindow.hpp
  ReadStateDelegate.cpp
  ReadStateDelegate.hpp
  SafeHtmlView.cpp
  SafeHtmlView.hpp
  Theme.cpp
  Theme.hpp
  Updater.cpp
  Updater.hpp
)
target_link_libraries(zfeed PRIVATE zfeed_core Qt6::Widgets)
zfeed_set_warnings(zfeed)

qt_add_resources(zfeed zfeed_icons
  BASE "${CMAKE_SOURCE_DIR}/assets"
  PREFIX "/zfeed"
  FILES
    "${CMAKE_SOURCE_DIR}/assets/icons/zfeed-icon-32.png"
    "${CMAKE_SOURCE_DIR}/assets/icons/zfeed-icon-128.png"
    "${CMAKE_SOURCE_DIR}/assets/icons/zfeed-icon-256.png"
    "${CMAKE_SOURCE_DIR}/assets/icons/zfeed-icon-512.png")
