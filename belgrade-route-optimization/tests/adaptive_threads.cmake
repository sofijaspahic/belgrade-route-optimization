cmake_minimum_required(VERSION 3.16)
string(RANDOM LENGTH 12 id)
set(root "${CMAKE_CURRENT_BINARY_DIR}/adaptive-${id}")
file(MAKE_DIRECTORY "${root}")
file(READ "${SOURCE}/tests/data/integration.yaml.in" config)
string(REGEX REPLACE "scenario: @CONFIG@.*" "" config "${config}")
string(APPEND config "
adaptive:
  master_seed: 550
  replications: 1
  pilot_n: 6
  min_main_n: 6
  max_total_n: 14
  fixed_n: 14
  epsilon_s: 80
  boundaries: [0, 0.25, 0.75, 1]
  probabilities: [0.25, 0.5, 0.25]
  matched: true
")
file(WRITE "${root}/test.yaml" "${config}")
foreach(p IN ITEMS 1 2)
  if(p EQUAL 1)
    set(execution "execution:\n  optimized: false\n  io: legacy\n")
  else()
    set(execution "execution:\n  optimized: true\n  io: export\n  schedule: guided\n  chunk: 1\n")
  endif()
  file(WRITE "${root}/test.yaml" "${config}${execution}")
  execute_process(COMMAND "${RUNNER}" "${root}/test.yaml" "${root}/${p}" "${p}"
                  WORKING_DIRECTORY "${SOURCE}" RESULT_VARIABLE rc)
  if(NOT rc EQUAL 0)
    message(FATAL_ERROR "Adaptive run failed")
  endif()
endforeach()
file(GLOB_RECURSE files RELATIVE "${root}/1" "${root}/1/*.csv")
foreach(file IN LISTS files)
  if(file STREQUAL "comparison.csv")
    continue()
  endif()
  if(file STREQUAL "replications.csv" OR file MATCHES "scenarios.csv$")
    foreach(p IN ITEMS 1 2)
      file(STRINGS "${root}/${p}/${file}" lines)
      list(REMOVE_AT lines 0)
      set(normalized "")
      if(file STREQUAL "replications.csv")
        list(LENGTH lines n)
        if(NOT n EQUAL 9)
          message(FATAL_ERROR "Expected all three policies per method")
        endif()
      endif()
      foreach(line IN LISTS lines)
        string(REPLACE "," ";" fields "${line}")
        if(file STREQUAL "replications.csv")
          list(SUBLIST fields 0 37 fields)
          list(REMOVE_AT fields 6)
        else()
          list(REMOVE_AT fields 18)
        endif()
        string(APPEND normalized "${fields}\n")
      endforeach()
      if(p EQUAL 1)
        set(expected "${normalized}")
      elseif(NOT expected STREQUAL normalized)
        message(FATAL_ERROR "Thread-dependent ${file}")
      endif()
    endforeach()
  else()
    file(SHA256 "${root}/1/${file}" first)
    file(SHA256 "${root}/2/${file}" second)
    if(NOT first STREQUAL second)
      message(FATAL_ERROR "Thread-dependent ${file}")
    endif()
  endif()
endforeach()

# A censored pilot cannot be used to choose N, and a censored baseline has no CI.
string(REPLACE "duration_seconds: 7000" "duration_seconds: 120" config "${config}")
file(WRITE "${root}/short.yaml" "${config}")
execute_process(COMMAND "${RUNNER}" "${root}/short.yaml" "${root}/short" 2
                WORKING_DIRECTORY "${SOURCE}" RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "Censoring run failed")
endif()
file(READ "${root}/short/replications.csv" report)
foreach(m IN ITEMS plain antithetic stratified)
  if(EXISTS "${root}/short/${m}/1/main" OR NOT report MATCHES "${m},adaptive,[^\n]*pilot_incomplete" OR
     NOT report MATCHES "${m},fixed,[^\n]*main_incomplete")
    message(FATAL_ERROR "Incorrect incomplete handling for ${m}")
  endif()
endforeach()
