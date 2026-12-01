cmake_minimum_required(VERSION 3.19)

if(NOT DEFINED ARCHIVE OR NOT EXISTS "${ARCHIVE}")
  message(FATAL_ERROR "Specify -DARCHIVE=<distribution zip>")
endif()
if(NOT DEFINED WORK_DIR OR WORK_DIR STREQUAL "" OR EXISTS "${WORK_DIR}")
  message(FATAL_ERROR "Specify -DWORK_DIR=<new directory>")
endif()
get_filename_component(WORK_DIR "${WORK_DIR}" ABSOLUTE)
get_filename_component(ARCHIVE "${ARCHIVE}" ABSOLUTE)
set(dist "${WORK_DIR}/unpacked")
file(MAKE_DIRECTORY "${dist}")
file(ARCHIVE_EXTRACT INPUT "${ARCHIVE}" DESTINATION "${dist}")

if(CMAKE_HOST_WIN32)
  set(suffix ".exe")
endif()

function(verify_batch mode manifest solver expected)
  set(output "${WORK_DIR}/${mode}")
  execute_process(
    COMMAND "${dist}/arrcea_batch${suffix}" "${mode}" "${dist}/examples/${manifest}"
            "${dist}/cea/bin/${solver}${suffix}" "${output}" "${dist}/cea/data" 60
    WORKING_DIRECTORY "${WORK_DIR}"
    RESULT_VARIABLE result
    TIMEOUT 120
  )
  if(NOT result STREQUAL "0")
    message(FATAL_ERROR "Packaged ${mode} smoke test failed: ${result}")
  endif()
  file(READ "${output}/case_status.csv" statuses)
  string(REGEX MATCHALL "\"(${expected})\"" matches "${statuses}")
  list(LENGTH matches count)
  if(NOT count EQUAL 6)
    message(FATAL_ERROR "Expected six ${expected} cases; found ${count}")
  endif()
endfunction()

verify_batch(run-api api_batch.csv arrcea_api_worker API_CONVERGED)
verify_batch(run batch.csv cea OUTPUT_REVIEW_REQUIRED)
message(STATUS "Extracted distribution: API and native batch smoke tests passed")
