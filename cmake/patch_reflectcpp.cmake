# Workaround for MSVC 14.5x (Visual Studio 2026): it rejects decltype() of a function
# template specialization whose 'auto' return type has not been deduced yet
# (error C3539 in rfl/view_t.hpp). Taking decltype() of a call expression forces the
# deduction and means the same thing, so this is safe for every compiler.
#
# Run by FetchContent as PATCH_COMMAND inside the reflect-cpp source directory.
# Idempotent: files that are already patched are left alone.

function(patch_file path old new)
  file(READ "${path}" content)
  string(FIND "${content}" "${new}" already_patched)
  if(NOT already_patched EQUAL -1)
    return()
  endif()
  string(FIND "${content}" "${old}" found)
  if(found EQUAL -1)
    message(FATAL_ERROR "patch_reflectcpp: expected code not found in ${path}. "
                        "reflect-cpp changed; review cmake/patch_reflectcpp.cmake.")
  endif()
  string(REPLACE "${old}" "${new}" content "${content}")
  file(WRITE "${path}" "${content}")
endfunction()

patch_file("include/rfl/view_t.hpp"
"using view_t =
    std::invoke_result_t<decltype(Processors<Ps...>::template process<
                                  T, internal::ptr_named_tuple_t<T>>),
                         internal::ptr_named_tuple_t<T>>;"
"using view_t = decltype(Processors<Ps...>::template process<
                        T, internal::ptr_named_tuple_t<T>>(
    std::declval<internal::ptr_named_tuple_t<T>>()));")

patch_file("include/rfl/internal/processed_t.hpp"
"  using type = typename remove_ptrs_nt<
      std::invoke_result_t<decltype(Processors<Ps...>::template process<
                                    StructType, PtrNamedTupleType>),
                           PtrNamedTupleType>>::NamedTupleType;"
"  using type = typename remove_ptrs_nt<decltype(Processors<Ps...>::template process<
      StructType, PtrNamedTupleType>(std::declval<PtrNamedTupleType>()))>::NamedTupleType;")

# std::declval lives in <utility>.
patch_file("include/rfl/view_t.hpp" "#include <type_traits>\n" "#include <type_traits>\n#include <utility>\n")
patch_file("include/rfl/internal/processed_t.hpp" "#include <type_traits>\n" "#include <type_traits>\n#include <utility>\n")
