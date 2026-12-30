if(NOT DEFINED PROJECT_ROOT)
  message(FATAL_ERROR "PROJECT_ROOT is required")
endif()

set(SCENARIO "${PROJECT_ROOT}/data/palata_nauke/palata_nauke_scenario.json")
set(MAP "${PROJECT_ROOT}/data/palata_nauke/palata_nauke.geojson")
set(RAW "${PROJECT_ROOT}/data/palata_nauke/palata_nauke_overpass.json")

foreach(path IN ITEMS "${SCENARIO}" "${MAP}" "${RAW}")
  if(NOT EXISTS "${path}")
    message(FATAL_ERROR "Missing map artifact: ${path}")
  endif()
endforeach()

file(SIZE "${MAP}" MAP_SIZE)
if(MAP_SIZE LESS 100000)
  message(FATAL_ERROR "GeoJSON is unexpectedly small: ${MAP_SIZE} bytes")
endif()

file(READ "${SCENARIO}" SCENARIO_TEXT)
file(READ "${MAP}" MAP_TEXT LIMIT 1000000)
foreach(needle IN ITEMS
    "44.8083693"
    "20.463491"
    "Kralja Milana"
    "Kneza Milosa")
  string(FIND "${SCENARIO_TEXT}" "${needle}" POSITION)
  if(POSITION EQUAL -1)
    message(FATAL_ERROR "Scenario is missing ${needle}")
  endif()
endforeach()

foreach(needle IN ITEMS "Краља Милана" "Кнеза Милоша" "traffic_signals")
  string(FIND "${MAP_TEXT}" "${needle}" POSITION)
  if(POSITION EQUAL -1)
    message(FATAL_ERROR "GeoJSON is missing ${needle}")
  endif()
endforeach()

message(STATUS "Validated real OSM map (${MAP_SIZE} bytes)")
