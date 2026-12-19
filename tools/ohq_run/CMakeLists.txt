cmake_minimum_required(VERSION 3.20)
project(ohq_run CXX)
set(CMAKE_CXX_STANDARD 17)
find_package(Qt6 REQUIRED COMPONENTS Core)
find_package(OpenMP)
set(OHQ ${CMAKE_CURRENT_SOURCE_DIR}/../../external/OpenHydroQual)
# The OpenHydroQual engine library: built here from the submodule unless
# -DOHQLIB=/path/to/libOHQLib.so names one built already.
set(OHQLIB "" CACHE FILEPATH "Prebuilt OpenHydroQual engine library (optional)")
if(NOT OHQLIB)
  add_subdirectory(${OHQ}/OHQLib ohqlib)
  set(OHQLIB OHQLib)
endif()
add_executable(ohq_run ohq_run.cpp ../../src/calibration.cpp ../../src/experiments.cpp ../../src/gifmodui.cpp ../../src/gexpr.cpp ../../src/legacy.cpp)
target_include_directories(ohq_run PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../src ${OHQ}/aquifolium/include ${OHQ}/aquifolium/include/GA ${OHQ}/aquifolium/include/LM ${OHQ}/aquifolium/include/MCMC ${OHQ}/aquifolium/src ${OHQ}/jsoncpp/include ${OHQ})
target_compile_definitions(ohq_run PRIVATE Terminal_version Q_JSON_SUPPORT GSL ubuntu_version ARMA_USE_LAPACK ARMA_USE_BLAS)
target_link_libraries(ohq_run Qt6::Core ${OHQLIB} armadillo gsl gslcblas OpenMP::OpenMP_CXX openblas)

# C++ port of GIFMod's expression syntax checked against the Python reference:
#   test_gexpr tests/gexpr/cases.json
add_executable(test_gexpr ../../tests/gexpr/test_gexpr.cpp ../../src/gexpr.cpp)
target_include_directories(test_gexpr PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../src)
target_link_libraries(test_gexpr Qt6::Core)
