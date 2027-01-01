add_library(zfeed_core STATIC
  Schema.cpp
  Schema.hpp
  Store.cpp
  Store.hpp
  Rules.cpp
  Rules.hpp
  FeedParser.cpp
  FeedParser.hpp
  HtmlSanitizer.cpp
  ArticleHtml.cpp
  ArticleHtml.hpp
  HtmlSanitizer.hpp
  Fetcher.cpp
  Fetcher.hpp
  Update.cpp
  Update.hpp
  LinuxUpdate.hpp
  Minisign.cpp
  Minisign.hpp
  UpdateSigningKey.cpp
)
target_include_directories(zfeed_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${ZFEED_GENERATED_DIR})
target_link_libraries(zfeed_core PUBLIC Qt6::Core Qt6::Gui Qt6::Network Qt6::Sql)

find_package(PkgConfig REQUIRED)
pkg_check_modules(SODIUM REQUIRED IMPORTED_TARGET libsodium>=1.0.18)
target_link_libraries(zfeed_core PUBLIC PkgConfig::SODIUM)
zfeed_set_warnings(zfeed_core)
