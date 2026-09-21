add_executable(rainfall_host_contract_test host_contract_test.cpp)
target_link_libraries(rainfall_host_contract_test PRIVATE rainfall)
if(NOT RAINFALL_INCLUDE_GX_API)
    target_compile_definitions(rainfall_host_contract_test
        PRIVATE RAINFALL_TEST_HOST_PROVIDES_GX=1)
endif()

add_test(NAME rainfall.host-contract COMMAND rainfall_host_contract_test)
set_tests_properties(rainfall.host-contract PROPERTIES TIMEOUT 30)
