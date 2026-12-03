# Downloads `url` to `destination` once and checks it against `sha256`.
# Sets `resultVariable` to TRUE when the file is there with that hash. A
# failed download or a wrong hash warns and sets it to FALSE, so configure
# still succeeds offline.
function(miro_download_pinned_file url sha256 destination resultVariable)
    if (EXISTS "${destination}")
        file(SHA256 "${destination}" existingHash)

        if (existingHash STREQUAL sha256)
            set(${resultVariable} TRUE PARENT_SCOPE)
            return()
        endif ()
    endif ()

    message(STATUS "Downloading ${url}")
    set(partialDownload "${destination}.part")
    file(DOWNLOAD "${url}" "${partialDownload}" STATUS downloadStatus TLS_VERIFY ON)
    list(GET downloadStatus 0 downloadCode)

    if (NOT downloadCode EQUAL 0)
        list(GET downloadStatus 1 downloadMessage)
        file(REMOVE "${partialDownload}")
        message(WARNING
                "Could not download ${url} (${downloadMessage}). "
                "The tests that need it are left out of this build.")
        set(${resultVariable} FALSE PARENT_SCOPE)
        return()
    endif ()

    file(SHA256 "${partialDownload}" downloadedHash)

    if (NOT downloadedHash STREQUAL sha256)
        file(REMOVE "${partialDownload}")
        message(WARNING
                "${url} downloaded with SHA-256 ${downloadedHash}, not the pinned "
                "${sha256}. The tests that need it are left out of this build.")
        set(${resultVariable} FALSE PARENT_SCOPE)
        return()
    endif ()

    file(RENAME "${partialDownload}" "${destination}")
    set(${resultVariable} TRUE PARENT_SCOPE)
endfunction()
