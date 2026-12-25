# Only prune obsolete Vite entry bundles in the generated application directory.
# Do not clear the entire directory: packagers can keep other files alongside it.
if(NOT EXISTS "${UI_SOURCE}/index.html" OR NOT UI_OUTPUT MATCHES "[/\\\\]ui$")
    message(FATAL_ERROR "Missing panel build or invalid output directory")
endif()
file(MAKE_DIRECTORY "${UI_OUTPUT}")
file(COPY "${UI_SOURCE}/" DESTINATION "${UI_OUTPUT}")
file(GLOB bundles RELATIVE "${UI_OUTPUT}" "${UI_OUTPUT}/assets/index-*.js"
    "${UI_OUTPUT}/assets/cover-*.webp"
    "${UI_OUTPUT}/assets/runtime-*.js" "${UI_OUTPUT}/assets/index-*.css"
    "${UI_OUTPUT}/assets/alps-*.webp" "${UI_OUTPUT}/assets/dunes-*.webp" "${UI_OUTPUT}/assets/orbit-*.webp")
foreach(bundle IN LISTS bundles)
    if(NOT EXISTS "${UI_SOURCE}/${bundle}" AND bundle MATCHES "^assets/((index|runtime)-[A-Za-z0-9_-]+[.](js|css)|(alps|dunes|orbit)-[A-Za-z0-9_-]+[.]webp|cover-[0-9a-f]+[.]webp)$")
        file(REMOVE "${UI_OUTPUT}/${bundle}")
    endif()
endforeach()
