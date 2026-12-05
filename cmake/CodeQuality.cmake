# Formatting and static analysis for our own sources (src/, tests/), never for fetched
# dependencies or Qt's generated code. Every tool is optional: a target only exists when its
# tool is installed.
#
#   cmake --build --preset format          clang-format, rewrites files in place
#   cmake --build --preset format-check    clang-format, fails on unformatted files (CI)
#   cmake --build --preset tidy            clang-tidy over the whole project
#   cmake --build --preset tidy-fix        clang-tidy, applies the automatic fixes
#   cmake --build --preset clazy           clazy, Qt-specific checks
#   cmake --build --preset cppcheck        cppcheck
#   cmake --build --preset check           all of the checks above, without changing files
#
# -DWCX_CLANG_TIDY=ON runs clang-tidy on every file as it compiles (the `lint` configure preset).
# -DWCX_SANITIZE=ON builds with AddressSanitizer and UndefinedBehaviorSanitizer (GCC/Clang).
# -DWCX_LINT_STRICT=ON makes tidy, clazy and cppcheck fail on any finding (otherwise they report).

option(WCX_CLANG_TIDY "Run clang-tidy while compiling" OFF)
option(WCX_SANITIZE "Build with address and undefined behaviour sanitizers" OFF)
option(WCX_LINT_STRICT "Analyzers fail on findings instead of only reporting them" OFF)
set(_wcx_tidy_strict)
set(_wcx_clazy_strict)
set(_wcx_cppcheck_strict)
if (WCX_LINT_STRICT)
    set(_wcx_tidy_strict "-warnings-as-errors=*")
    set(_wcx_clazy_strict "-extra-arg=-Werror")
    set(_wcx_cppcheck_strict --error-exitcode=1)
endif ()

file(GLOB_RECURSE WCX_QUALITY_SOURCES CONFIGURE_DEPENDS
        ${PROJECT_SOURCE_DIR}/src/*.cpp ${PROJECT_SOURCE_DIR}/src/*.h
        ${PROJECT_SOURCE_DIR}/tests/*.cpp ${PROJECT_SOURCE_DIR}/tests/*.h)
set(WCX_QUALITY_TUS ${WCX_QUALITY_SOURCES})
list(FILTER WCX_QUALITY_TUS INCLUDE REGEX "\\.cpp$")
set(WCX_OWN_TARGETS wcx_core)
foreach (t WorldCodexApp wcx_tests)
    if (TARGET ${t})
        list(APPEND WCX_OWN_TARGETS ${t})
    endif ()
endforeach ()
set(WCX_LINT_TARGETS)

# ---------------------------------------------------------------- clang-format
find_program(WCX_CLANG_FORMAT NAMES clang-format)
if (WCX_CLANG_FORMAT)
    add_custom_target(format
            COMMAND ${WCX_CLANG_FORMAT} -i ${WCX_QUALITY_SOURCES}
            WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
            COMMENT "Formatting sources with clang-format" VERBATIM)
    add_custom_target(format-check
            COMMAND ${WCX_CLANG_FORMAT} --dry-run --Werror ${WCX_QUALITY_SOURCES}
            WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
            COMMENT "Checking formatting with clang-format" VERBATIM)
    list(APPEND WCX_LINT_TARGETS format-check)
endif ()

# ---------------------------------------------------------------- clang-tidy
find_program(WCX_CLANG_TIDY_EXE NAMES clang-tidy)
find_program(WCX_RUN_CLANG_TIDY NAMES run-clang-tidy run-clang-tidy.py)
if (WCX_CLANG_TIDY_EXE AND WCX_RUN_CLANG_TIDY)
    # Generated moc/rcc code is compiled too; only check translation units under src/ and tests/.
    set(_wcx_tidy_filter "${PROJECT_SOURCE_DIR}/(src|tests)/.*\\.cpp$")
    add_custom_target(tidy
            COMMAND ${WCX_RUN_CLANG_TIDY} -quiet -p ${PROJECT_BINARY_DIR} ${_wcx_tidy_strict}
                -clang-tidy-binary ${WCX_CLANG_TIDY_EXE} ${_wcx_tidy_filter}
            WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
            COMMENT "Running clang-tidy" VERBATIM)
    add_custom_target(tidy-fix
            COMMAND ${WCX_RUN_CLANG_TIDY} -quiet -fix -format -p ${PROJECT_BINARY_DIR}
                -clang-tidy-binary ${WCX_CLANG_TIDY_EXE} ${_wcx_tidy_filter}
            WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
            COMMENT "Applying clang-tidy fixes" VERBATIM)
    # The generated sources (moc, rcc) need to exist before they can be analysed.
    add_dependencies(tidy ${WCX_OWN_TARGETS})
    add_dependencies(tidy-fix ${WCX_OWN_TARGETS})
    list(APPEND WCX_LINT_TARGETS tidy)
endif ()
if (WCX_CLANG_TIDY)
    if (NOT WCX_CLANG_TIDY_EXE)
        message(FATAL_ERROR "WCX_CLANG_TIDY is ON, but clang-tidy was not found")
    endif ()
    set_target_properties(${WCX_OWN_TARGETS} PROPERTIES CXX_CLANG_TIDY "${WCX_CLANG_TIDY_EXE}")
endif ()

# ---------------------------------------------------------------- clazy (Qt)
find_program(WCX_CLAZY NAMES clazy-standalone)
if (WCX_CLAZY)
    # level1 plus selected manual checks. Left out: qstring-allocations and qcolor-from-literal
    # (QString/QColor from literals are everywhere in the UI code and cost nothing that matters) and
    # detaching-member (flags every write to a container the class owns, where detaching is a no-op).
    set(WCX_CLAZY_CHECKS "level1,no-non-pod-global-static,no-qcolor-from-literal,qt6-deprecated-api-fixes,\
qt6-qhash-signature,missing-qobject-macro,unneeded-cast,assert-with-side-effects,\
container-inside-loop,heap-allocated-small-trivial-type,qhash-with-char-pointer-key,qproperty-type-mismatch,\
signal-with-return-value,use-chrono-in-qtimer,isempty-vs-count"
)
    add_custom_target(clazy
            COMMAND ${WCX_CLAZY} -p ${PROJECT_BINARY_DIR} -checks=${WCX_CLAZY_CHECKS}
                "-header-filter=${PROJECT_SOURCE_DIR}/(src|tests)/" -ignore-included-files ${_wcx_clazy_strict}
                ${WCX_QUALITY_TUS}
            WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
            COMMENT "Running clazy" VERBATIM)
    add_dependencies(clazy ${WCX_OWN_TARGETS})
    list(APPEND WCX_LINT_TARGETS clazy)
endif ()

# ---------------------------------------------------------------- cppcheck
find_program(WCX_CPPCHECK NAMES cppcheck)
if (WCX_CPPCHECK)
    add_custom_target(cppcheck
            COMMAND ${WCX_CPPCHECK} --project=${PROJECT_BINARY_DIR}/compile_commands.json
                "--file-filter=${PROJECT_SOURCE_DIR}/src/*" "--file-filter=${PROJECT_SOURCE_DIR}/tests/*"
                --enable=warning,style,performance,portability --library=qt --std=c++20
                --inline-suppr --suppress=missingIncludeSystem --suppress=unmatchedSuppression
                --suppress=unusedStructMember --suppress=unknownMacro
                # covered by clang-tidy (which honours the NOLINTs), or noise for this code base
                --suppress=noExplicitConstructor --suppress=shadowFunction --suppress=useStlAlgorithm
                "--suppress=*:${PROJECT_BINARY_DIR}/*"
                --cppcheck-build-dir=${PROJECT_BINARY_DIR}/cppcheck ${_wcx_cppcheck_strict} --quiet
                -j 4
            WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
            COMMENT "Running cppcheck" VERBATIM)
    file(MAKE_DIRECTORY ${PROJECT_BINARY_DIR}/cppcheck)
    add_dependencies(cppcheck ${WCX_OWN_TARGETS})
    list(APPEND WCX_LINT_TARGETS cppcheck)
endif ()

if (WCX_LINT_TARGETS)
    add_custom_target(lint)
    add_dependencies(lint ${WCX_LINT_TARGETS})
endif ()

# ---------------------------------------------------------------- sanitizers
if (WCX_SANITIZE)
    if (MSVC)
        target_compile_options(wcx_core PUBLIC /fsanitize=address)
    else ()
        set(_wcx_san -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined)
        target_compile_options(wcx_core PUBLIC ${_wcx_san})
        target_link_options(wcx_core PUBLIC ${_wcx_san})
    endif ()
endif ()
