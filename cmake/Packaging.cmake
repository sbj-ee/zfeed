# Install rules + CPack: .deb on Linux amd64. The macOS DMG is planned for v0.5.
include(GNUInstallDirs)
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_SOURCE_DIR}/LICENSE")
set(CPACK_PACKAGE_NAME "zfeed")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_PACKAGE_VENDOR "Stephen B. Johnson")
set(CPACK_PACKAGE_CONTACT "Stephen B. Johnson <49662809+sbj-ee@users.noreply.github.com>")
set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/sbj-ee/zfeed")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Local RSS and Atom feed reader (Qt 6)")

if(UNIX AND NOT APPLE)
  install(TARGETS zfeed RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
  configure_file("${CMAKE_SOURCE_DIR}/cmake/install-desktop.cmake.in"
                 "${CMAKE_BINARY_DIR}/install-desktop.cmake" @ONLY)
  install(SCRIPT "${CMAKE_BINARY_DIR}/install-desktop.cmake")
  foreach(size 16 24 32 48 64 128 256 512)
    install(FILES "${CMAKE_SOURCE_DIR}/assets/icons/zfeed-icon-${size}.png"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/${size}x${size}/apps"
            RENAME zfeed.png)
  endforeach()
  install(FILES "${CMAKE_SOURCE_DIR}/assets/icons/zfeed.svg"
          DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps"
          RENAME zfeed.svg)
  install(FILES ${CMAKE_SOURCE_DIR}/LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/doc/zfeed RENAME copyright)
  set(CPACK_GENERATOR "DEB")
  set(CPACK_DEBIAN_FILE_NAME "DEB-DEFAULT")
  set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
  set(CPACK_DEBIAN_PACKAGE_SECTION "net")
endif()
include(CPack)
