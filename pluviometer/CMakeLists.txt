set(PLUVIOMETER_DIR ${CMAKE_CURRENT_SOURCE_DIR})
file(GLOB_RECURSE PLUVIOMETER_SCENES CONFIGURE_DEPENDS ${PLUVIOMETER_DIR}/tests/*.c)

set(PLUVIOMETER_SCENE_LIST ${CMAKE_CURRENT_BINARY_DIR}/gxt_all.c)
execute_process(COMMAND sh ${PLUVIOMETER_DIR}/tools/gen_all.sh ${PLUVIOMETER_SCENE_LIST} ${PLUVIOMETER_DIR}/tests)

add_executable(pluviometer ${PLUVIOMETER_DIR}/runner/main.cpp ${PLUVIOMETER_SCENE_LIST} ${PLUVIOMETER_SCENES})
target_include_directories(pluviometer PRIVATE ${PLUVIOMETER_DIR}/include ${CMAKE_CURRENT_SOURCE_DIR}/../external/stb)
target_compile_definitions(pluviometer PRIVATE GXT_EXPECTED_DIR="${PLUVIOMETER_DIR}/expected")
target_link_libraries(pluviometer PRIVATE rainfall)
set_target_properties(pluviometer PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR})

foreach(scene ${PLUVIOMETER_SCENES})
    file(RELATIVE_PATH rel ${PLUVIOMETER_DIR}/tests ${scene})
    string(REGEX REPLACE "\\.c$" "" name ${rel})
    string(REPLACE "/" "." label ${name})
    add_test(NAME pluviometer.${label} COMMAND pluviometer ${name})
    set_tests_properties(pluviometer.${label} PROPERTIES TIMEOUT 120 ENVIRONMENT "GXT_DIFF_DIR=${CMAKE_CURRENT_BINARY_DIR}")
endforeach()
