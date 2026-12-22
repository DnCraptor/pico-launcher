include_guard(GLOBAL)

# Build an emulator with the current pico-launcher main instead of the commit
# its repository records for the launcher submodule.
#
#   include("${CMAKE_CURRENT_SOURCE_DIR}/launcher/cmake/LauncherFollowMain.cmake")
#   ch_launcher_follow_main("${CMAKE_CURRENT_SOURCE_DIR}/launcher")
#   add_subdirectory(launcher EXCLUDE_FROM_ALL)
#
# LAUNCHER_FOLLOW_MAIN (ON): each configure fetches origin/main and checks it
# out, detached, in the submodule. Without network, git or with local changes
# in the submodule it warns and builds what is checked out. OFF: the recorded
# commit as it is (release builds, work inside the submodule).
option(LAUNCHER_FOLLOW_MAIN "Build with the current pico-launcher main (fetched at configure)" ON)

function(ch_launcher_follow_main dir)
    if (NOT LAUNCHER_FOLLOW_MAIN)
        return()
    endif()
    find_package(Git QUIET)
    if (NOT GIT_FOUND OR NOT EXISTS "${dir}/.git")
        message(WARNING "LAUNCHER_FOLLOW_MAIN: no git or no submodule checkout in ${dir}; building it as it is")
        return()
    endif()
    execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${dir}" status --porcelain --untracked-files=no
        OUTPUT_VARIABLE changes RESULT_VARIABLE status_result ERROR_QUIET)
    if (NOT status_result EQUAL 0 OR changes)
        message(WARNING "LAUNCHER_FOLLOW_MAIN: local changes in ${dir}; building them, main not fetched")
        return()
    endif()
    execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${dir}" fetch --quiet origin main
        RESULT_VARIABLE fetch_result ERROR_VARIABLE fetch_error OUTPUT_QUIET TIMEOUT 120)
    if (NOT fetch_result EQUAL 0)
        string(STRIP "${fetch_error}" fetch_error)
        message(WARNING "LAUNCHER_FOLLOW_MAIN: cannot fetch pico-launcher main (${fetch_error}); building what is checked out")
    else()
        execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${dir}" checkout --quiet --detach FETCH_HEAD
            RESULT_VARIABLE checkout_result ERROR_VARIABLE checkout_error)
        if (NOT checkout_result EQUAL 0)
            string(STRIP "${checkout_error}" checkout_error)
            message(WARNING "LAUNCHER_FOLLOW_MAIN: cannot check out main (${checkout_error}); building what is checked out")
        endif()
    endif()
    execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${dir}" log -1 --format=%h%x20%s
        OUTPUT_VARIABLE head OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    message(STATUS "pico-launcher: ${head}")
endfunction()
