cmake_minimum_required(VERSION 3.21)

# The source files are complete CEA fixed-width databases.
foreach(input CEA_EXECUTABLE THERMO_INPUT TRANSPORT_INPUT)
  if(NOT DEFINED ${input} OR NOT EXISTS "${${input}}" OR IS_DIRECTORY "${${input}}")
    message(FATAL_ERROR "Specify -D${input}=<file>")
  endif()
  get_filename_component(${input} "${${input}}" ABSOLUTE)
endforeach()

if(NOT DEFINED OUTPUT_DIR OR OUTPUT_DIR STREQUAL "")
  message(FATAL_ERROR "Specify -DOUTPUT_DIR=<new directory>")
endif()
get_filename_component(OUTPUT_DIR "${OUTPUT_DIR}" ABSOLUTE)
get_filename_component(parent "${OUTPUT_DIR}" DIRECTORY)
if(EXISTS "${OUTPUT_DIR}" OR IS_SYMLINK "${OUTPUT_DIR}" OR NOT IS_DIRECTORY "${parent}")
  message(FATAL_ERROR "Choose a new output directory with an existing parent: ${OUTPUT_DIR}")
endif()

string(RANDOM LENGTH 16 ALPHABET 0123456789abcdef suffix)
set(stage "${parent}/.arrcea-database-${suffix}")
file(MAKE_DIRECTORY "${stage}")
file(COPY_FILE "${THERMO_INPUT}" "${stage}/thermo.inp" RESULT thermo_copy)
file(COPY_FILE "${TRANSPORT_INPUT}" "${stage}/trans.inp" RESULT trans_copy)
if(NOT thermo_copy STREQUAL "0" OR NOT trans_copy STREQUAL "0")
  file(REMOVE_RECURSE "${stage}")
  message(FATAL_ERROR "Could not copy the CEA database inputs: ${thermo_copy}; ${trans_copy}")
endif()

execute_process(
  COMMAND "${CEA_EXECUTABLE}" --compile-thermo thermo.inp --compile-trans trans.inp
  WORKING_DIRECTORY "${stage}"
  OUTPUT_VARIABLE compiler_output
  ERROR_VARIABLE compiler_error
  RESULT_VARIABLE result
)
if(NOT result STREQUAL "0" OR NOT EXISTS "${stage}/thermo.lib" OR NOT EXISTS "${stage}/trans.lib")
  file(REMOVE_RECURSE "${stage}")
  message(FATAL_ERROR "CEA compilation failed (${result})\n${compiler_output}${compiler_error}")
endif()

file(WRITE "${stage}/compile.log" "${compiler_output}${compiler_error}")
set(checksums "")
foreach(name thermo.inp trans.inp thermo.lib trans.lib)
  file(SIZE "${stage}/${name}" bytes)
  if(bytes EQUAL 0)
    file(REMOVE_RECURSE "${stage}")
    message(FATAL_ERROR "CEA database file is empty: ${name}")
  endif()
  file(SHA256 "${stage}/${name}" hash)
  string(APPEND checksums "${hash}  ${name}\n")
endforeach()
file(WRITE "${stage}/SHA256SUMS" "${checksums}")

# Serialize publication to the same destination. Directory rename keeps the
# compiled libraries and their provenance together.
file(LOCK "${OUTPUT_DIR}.arrcea.lock" GUARD PROCESS TIMEOUT 10 RESULT_VARIABLE locked)
if(NOT locked STREQUAL "0" OR EXISTS "${OUTPUT_DIR}" OR IS_SYMLINK "${OUTPUT_DIR}")
  file(REMOVE_RECURSE "${stage}")
  message(FATAL_ERROR "Could not reserve new database directory: ${OUTPUT_DIR}")
endif()
file(RENAME "${stage}" "${OUTPUT_DIR}" RESULT published)
if(NOT published STREQUAL "0")
  file(REMOVE_RECURSE "${stage}")
  message(FATAL_ERROR "Could not install database bundle: ${published}")
endif()

message(STATUS "CEA database bundle: ${OUTPUT_DIR}")
