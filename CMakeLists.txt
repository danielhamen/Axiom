cmake_minimum_required(VERSION 3.20)
project(Axiom)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

file(GLOB_RECURSE SOURCES CONFIGURE_DEPENDS
    src/*.cpp
)

add_executable(axiom ${SOURCES})

enable_testing()
find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(
        NAME axiom_language_suite
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/axiom_language_tests.py
                --axiom $<TARGET_FILE:axiom>
                --project-root ${CMAKE_CURRENT_SOURCE_DIR}
    )
    if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/../axiom-ic/build/aic)
        add_test(
            NAME axiom_repl_suite
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/axiom_repl_tests.py
                    --axiom $<TARGET_FILE:axiom>
                    --aic ${CMAKE_CURRENT_SOURCE_DIR}/../axiom-ic/build/aic
        )
    endif()
endif()
