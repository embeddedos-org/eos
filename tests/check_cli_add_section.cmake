# eos add must put the package in the config's packages section.
#
# cmd_add() appended the entry at the end of an existing config, so it
# landed under whatever section came last -- "system:" in the examples,
# "toolchain:" below -- and eos info loaded no such package, although eos
# add had reported "Added". Run with:
#   cmake -DEOS=<path to eos> -DWORK=<scratch dir> -P check_cli_add_section.cmake
if(NOT EOS OR NOT WORK)
    message(FATAL_ERROR "EOS and WORK must be set")
endif()
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")

function(eos_add_then_info name yaml expect)
    set(cfg "${WORK}/${name}.yaml")
    file(WRITE "${cfg}" "${yaml}")
    execute_process(COMMAND "${EOS}" add zlib -c "${cfg}"
                    RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE out)
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "${name}: eos add failed (${rc}):\n${out}")
    endif()
    execute_process(COMMAND "${EOS}" info -c "${cfg}"
                    RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE out)
    file(READ "${cfg}" written)
    foreach(re IN LISTS expect)
        if(NOT out MATCHES "${re}")
            message(FATAL_ERROR "${name}: eos info lacks '${re}'.\n"
                    "Config written:\n${written}\neos info:\n${out}")
        endif()
    endforeach()
endfunction()

# No packages section, another section last (as in examples/posix-app).
eos_add_then_info(no_packages_section
"project:\n  name: p\n  version: 1.0\n\nsystem:\n  kind: rtos\n  entry: main.c\n"
"Packages \\(1\\);zlib")

# A packages section followed by another section.
eos_add_then_info(packages_then_toolchain
"project:\n  name: p\n  version: 1.0\n\npackages:\n  - name: foo\n    version: 1.0\n\ntoolchain:\n  target: aarch64-linux-gnu\n"
"Packages \\(2\\);foo;zlib;aarch64-linux-gnu")
