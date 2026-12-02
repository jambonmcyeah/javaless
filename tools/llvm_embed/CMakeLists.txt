cmake_minimum_required(VERSION 3.20)
project(ExecappLLVM LANGUAGES C CXX)

if(NOT EXISTS "${EXECAPP_LLVM_SOURCE}/llvm/CMakeLists.txt" OR
   NOT EXISTS "${EXECAPP_LLVM_SOURCE}/lld/CMakeLists.txt")
  message(FATAL_ERROR "EXECAPP_LLVM_SOURCE must be the BCR-resolved LLVM source tree")
endif()
if(NOT EXECAPP_LLVM_TARGET MATCHES "^(X86|AArch64)$")
  message(FATAL_ERROR "Select the APK's X86 or AArch64 backend")
endif()

add_subdirectory("${EXECAPP_LLVM_SOURCE}/llvm" llvm)
include("${EXECAPP_LLVM_SOURCE}/llvm/cmake/modules/LLVM-Config.cmake")

# Use upstream's component dependency graph, including the selected target's
# transitive static libraries and the libraries actually used by LLD. In
# particular ELF's LTO/Passes dependencies must not be lost when it is embedded.
explicit_map_components_to_libraries(EXECAPP_LLVM_LIBRARIES
  Core Support Object Target MC CodeGen AsmPrinter SelectionDAG
  ${EXECAPP_LLVM_TARGET}CodeGen ${EXECAPP_LLVM_TARGET}Desc ${EXECAPP_LLVM_TARGET}Info)
set(EXECAPP_LLD_LIBRARIES lldELF lldCommon)
foreach(library IN LISTS EXECAPP_LLD_LIBRARIES)
  if(NOT TARGET ${library})
    message(FATAL_ERROR "Enable the pinned LLD project before embedding ${library}")
  endif()
  get_target_property(dependencies ${library} LINK_LIBRARIES)
  foreach(dependency IN LISTS dependencies)
    if(dependency MATCHES "^LLVM" AND TARGET ${dependency})
      list(APPEND EXECAPP_LLVM_LIBRARIES ${dependency})
    endif()
  endforeach()
endforeach()
llvm_expand_dependencies(EXECAPP_LLVM_LIBRARIES ${EXECAPP_LLVM_LIBRARIES})
list(REMOVE_DUPLICATES EXECAPP_LLVM_LIBRARIES)
if(NOT EXECAPP_LLVM_LIBRARIES)
  message(FATAL_ERROR "LLVM returned no component libraries")
endif()
foreach(required_library LLVMLTO LLVMPasses)
  if(NOT required_library IN_LIST EXECAPP_LLVM_LIBRARIES)
    message(FATAL_ERROR "LLD's transitive component graph lost ${required_library}")
  endif()
endforeach()
# Upstream configures all LLD drivers; this target builds and installs only
# Common and ELF. No LLD executable or COFF/MachO/MinGW/Wasm driver is requested.
set(EXECAPP_NATIVE_LIBRARIES ${EXECAPP_LLD_LIBRARIES} ${EXECAPP_LLVM_LIBRARIES})
add_custom_target(execapp_llvm DEPENDS ${EXECAPP_NATIVE_LIBRARIES})
install(TARGETS ${EXECAPP_NATIVE_LIBRARIES}
  ARCHIVE DESTINATION lib COMPONENT execapp-llvm)

install(DIRECTORY "${EXECAPP_LLVM_SOURCE}/lld/include/lld"
  DESTINATION include COMPONENT execapp-llvm FILES_MATCHING PATTERN "*.h")
get_target_property(lld_common_binary lldCommon BINARY_DIR)
get_filename_component(lld_binary "${lld_common_binary}" DIRECTORY)
install(FILES "${lld_binary}/include/lld/Common/Version.inc"
  DESTINATION include/lld/Common COMPONENT execapp-llvm)

set(library_names "")
foreach(library IN LISTS EXECAPP_NATIVE_LIBRARIES)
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
