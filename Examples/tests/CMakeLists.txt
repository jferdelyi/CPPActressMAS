# Tests of the examples: one folder per type, with the labels of the tests of the core.
#
#   iso/       iso       the behaviour of ActressMAS v3.1 (C#): its examples ported as they are, compared with the output
#                        of the C# originals (oracles); built with the tests, even without the programs of the examples
#   examples/  examples  the programs of this folder, when they are built (BUILD_EXAMPLES)
#
# tools/ produces the references of the C# (oracles, vectors) with the C# originals.

# Every program of the tests is built with the warnings of the project (CAM_WARNING_OPTIONS, root CMakeLists.txt)
add_compile_options(${CAM_WARNING_OPTIONS})

add_subdirectory(iso)
add_subdirectory(examples)
