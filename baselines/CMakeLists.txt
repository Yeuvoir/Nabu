set(D ${PROJECT_SOURCE_DIR}/candidates)
add_library(official-baselines STATIC ribbon/uint64.cpp burr/uint64.cpp ${D}/burr/sorter.cpp)
target_include_directories(official-baselines PRIVATE ${D}/fastfilter/src ${D}/fastfilter/benchmarks
  ${D}/xxhash ${D}/burr/tlx ${D}/burr/ips2ra/include ${D}/burr/DySECT ${D}/onetbb/include)
target_link_libraries(official-baselines PUBLIC Threads::Threads)
nabu_configure(official-baselines)
set(LSF_VLR ${D}/LearnedStaticFunction/lib/burr-vl)
add_executable(vl-burr vl-burr/uint64.cpp ${LSF_VLR}/sorter.cpp ${LSF_VLR}/tlx/tlx/logger/core.cpp)
target_include_directories(vl-burr PRIVATE vl-burr/compat ${D}/LearnedStaticFunction/include
  ${LSF_VLR} ${LSF_VLR}/ips2ra/include ${LSF_VLR}/DySECT ${LSF_VLR}/DySECT/module/xxhash
  ${LSF_VLR}/tlx ${D}/onetbb/include)
target_compile_features(vl-burr PRIVATE cxx_std_23)
nabu_configure(vl-burr)
set(CARAMEL ${D}/autocsf/CaramelDB)
set(CARAMEL_SOURCES ${CARAMEL}/src/Modulo2System.cc ${CARAMEL}/src/BitArray.cc
  ${CARAMEL}/src/construct/SpookyHash.cc ${CARAMEL}/src/solve/GaussianElimination.cc
  ${CARAMEL}/src/solve/HypergraphPeeler.cc ${CARAMEL}/src/solve/LazyGaussianElimination.cc
  ${CARAMEL}/src/solve/Solve.cc)
add_executable(autocsf autocsf/uint64.cpp ${CARAMEL_SOURCES})
set_target_properties(autocsf PROPERTIES CXX_STANDARD 17 CXX_EXTENSIONS OFF)
target_include_directories(autocsf PRIVATE ${CARAMEL} ${CARAMEL}/deps ${CARAMEL}/deps/cereal/include)
target_compile_options(autocsf PRIVATE -funroll-loops -ftree-vectorize)
nabu_configure(autocsf)
find_package(OpenSSL REQUIRED)
set(MULTICLASS_SOURCES ${D}/stem2/utils/farmhash.cpp ${D}/stem2/utils/common.cpp
  ${D}/stem2/utils/helpers.cpp ${D}/stem2/utils/input_types.cpp ${D}/stem2/utils/hashutil.cpp
  othello/support.cpp ${D}/othello_native/utils/hashutil.cc ${D}/othello_native/farmhash/farmhash.cc)
add_executable(multiclass-experiments ${PROJECT_SOURCE_DIR}/benchmarks/synthetic/multiclass.cpp ${MULTICLASS_SOURCES})
target_include_directories(multiclass-experiments PRIVATE ${PROJECT_SOURCE_DIR}/baselines/stem2/compat)
target_link_libraries(multiclass-experiments PRIVATE OpenSSL::Crypto Threads::Threads)
nabu_configure(multiclass-experiments)
set_target_properties(vl-burr autocsf multiclass-experiments PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR}/benchmarks/synthetic)
set(CARAMEL ${CARAMEL} PARENT_SCOPE)
set(CARAMEL_SOURCES ${CARAMEL_SOURCES} PARENT_SCOPE)
