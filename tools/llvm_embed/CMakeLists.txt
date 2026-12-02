cmake_minimum_required(VERSION 3.20)
project(ExecappLLVM LANGUAGES C CXX)

if(NOT EXISTS "${EXECAPP_LLVM_SOURCE}/llvm/CMakeLists.txt")
  message(FATAL_ERROR "EXECAPP_LLVM_SOURCE must be the BCR-resolved LLVM source tree")
endif()
if(NOT EXECAPP_LLVM_TARGET MATCHES "^(X86|AArch64)$")
  message(FATAL_ERROR "Select the APK/host's X86 or AArch64 backend")
endif()

add_subdirectory("${EXECAPP_LLVM_SOURCE}/llvm" llvm)
include("${EXECAPP_LLVM_SOURCE}/llvm/cmake/modules/LLVM-Config.cmake")

# Use upstream's component dependency graph, including the selected target's
# transitive static libraries. No Clang, WASM VM or LLVM interpreter is requested.
explicit_map_components_to_libraries(EXECAPP_LLVM_LIBRARIES
  Core Support Object Target MC CodeGen AsmPrinter SelectionDAG
  ${EXECAPP_LLVM_TARGET}CodeGen ${EXECAPP_LLVM_TARGET}Desc ${EXECAPP_LLVM_TARGET}Info)
list(REMOVE_DUPLICATES EXECAPP_LLVM_LIBRARIES)
if(NOT EXECAPP_LLVM_LIBRARIES)
  message(FATAL_ERROR "LLVM returned no component libraries")
endif()
add_custom_target(execapp_llvm DEPENDS ${EXECAPP_LLVM_LIBRARIES})
install(TARGETS ${EXECAPP_LLVM_LIBRARIES}
  ARCHIVE DESTINATION lib COMPONENT execapp-llvm)

set(library_names "")
foreach(library IN LISTS EXECAPP_LLVM_LIBRARIES)
  get_target_property(kind ${library} TYPE)
  if(NOT kind STREQUAL "STATIC_LIBRARY")
    message(FATAL_ERROR "LLVM component ${library} is not a static library")
  endif()
  string(APPEND library_names "lib/$<TARGET_FILE_NAME:${library}>\n")
endforeach()
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/execapp-llvm-libraries.txt"
  CONTENT "${library_names}")

get_property(system_libraries TARGET LLVMSupport PROPERTY LLVM_SYSTEM_LIBS)
set(system_flags "")
foreach(library IN LISTS system_libraries)
  if(library MATCHES "^-")
    string(APPEND system_flags "${library}\n")
  elseif(IS_ABSOLUTE "${library}")
    string(APPEND system_flags "${library}\n")
  else()
    string(APPEND system_flags "-l${library}\n")
  endif()
endforeach()
file(WRITE "${CMAKE_BINARY_DIR}/execapp-llvm-system-libs.txt" "${system_flags}")

if(NOT CMAKE_CROSSCOMPILING)
  add_dependencies(execapp_llvm llvm-config llvm-tblgen)
  install(TARGETS llvm-config llvm-tblgen
    RUNTIME DESTINATION bin COMPONENT execapp-llvm)
endif()
