# Warning flags for zfeed's own targets.
#   -DZFEED_WERROR=ON   treat warnings as errors (CI sets this)
option(ZFEED_WERROR "Treat compiler warnings in zfeed's own targets as errors" OFF)

function(zfeed_set_warnings target)
  target_compile_options(${target} PRIVATE
    -Wall -Wextra -Wpedantic -Wshadow -Wnon-virtual-dtor -Wold-style-cast
    -Wcast-align -Wunused -Woverloaded-virtual -Wnull-dereference)
  if(ZFEED_WERROR)
    target_compile_options(${target} PRIVATE -Werror)
  endif()
endfunction()
