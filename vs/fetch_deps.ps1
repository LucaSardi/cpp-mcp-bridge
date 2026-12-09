# Downloads the native third-party sources for the Visual Studio solution (BuildingApp.sln):
# reflect-cpp and Catch2, at the versions pinned below, into build\deps.
# Run automatically by vs\reflectcpp.vcxproj before compiling; does nothing when up to date.
# Needs git on PATH.
param(
  [string]$DepsDir = (Join-Path $PSScriptRoot '..\build\deps')
)
$ErrorActionPreference = 'Stop'

$ReflectCppTag = 'v0.27.1'
$Catch2Tag = 'v3.9.1'
$PatchRevision = '2'

$stamp = Join-Path $DepsDir ".stamp-reflectcpp-$ReflectCppTag-catch2-$Catch2Tag-patch$PatchRevision"
if (Test-Path $stamp) { exit 0 }

if (-not (Get-Command git -ErrorAction SilentlyContinue)) {
  throw 'fetch_deps: git was not found on PATH. Install Git for Windows and build again.'
}

New-Item -ItemType Directory -Force $DepsDir | Out-Null
Get-ChildItem $DepsDir -Filter '.stamp-*' -Force | Remove-Item -Force

function Get-Source([string]$name, [string]$url, [string]$tag) {
  $target = Join-Path $DepsDir $name
  if (Test-Path $target) { Remove-Item $target -Recurse -Force }
  Write-Host "fetch_deps: cloning $name $tag"
  git -c advice.detachedHead=false -c core.autocrlf=false clone --quiet --depth 1 --branch $tag $url $target
  if ($LASTEXITCODE -ne 0) { throw "fetch_deps: git clone of $name failed (exit code $LASTEXITCODE)." }
}

# Workaround for MSVC 14.5x (Visual Studio 2026): it rejects decltype() of a function
# template specialization whose 'auto' return type has not been deduced yet (error C3539
# in rfl/view_t.hpp). decltype() of a call expression forces the deduction and means the
# same thing. Drop the edits below once reflect-cpp ships a fix.
function Edit-Source([string]$path, [string]$old, [string]$new) {
  $old = $old.Replace("`r`n", "`n")
  $new = $new.Replace("`r`n", "`n")
  $content = [IO.File]::ReadAllText($path).Replace("`r`n", "`n")
  if ($content.Contains($new)) { return }
  if (-not $content.Contains($old)) {
    throw "fetch_deps: expected code not found in $path. reflect-cpp changed; review vs\fetch_deps.ps1."
  }
  [IO.File]::WriteAllText($path, $content.Replace($old, $new))
}

Get-Source 'reflect-cpp' 'https://github.com/getml/reflect-cpp.git' $ReflectCppTag
Get-Source 'Catch2' 'https://github.com/catchorg/Catch2.git' $Catch2Tag

$viewT = Join-Path $DepsDir 'reflect-cpp\include\rfl\view_t.hpp'
$processedT = Join-Path $DepsDir 'reflect-cpp\include\rfl\internal\processed_t.hpp'

Edit-Source $viewT @'
using view_t =
    std::invoke_result_t<decltype(Processors<Ps...>::template process<
                                  T, internal::ptr_named_tuple_t<T>>),
                         internal::ptr_named_tuple_t<T>>;
'@ @'
using view_t = decltype(Processors<Ps...>::template process<
                        T, internal::ptr_named_tuple_t<T>>(
    std::declval<internal::ptr_named_tuple_t<T>>()));
'@

Edit-Source $processedT @'
  using type = typename remove_ptrs_nt<
      std::invoke_result_t<decltype(Processors<Ps...>::template process<
                                    StructType, PtrNamedTupleType>),
                           PtrNamedTupleType>>::NamedTupleType;
'@ @'
  using type = typename remove_ptrs_nt<decltype(Processors<Ps...>::template process<
      StructType, PtrNamedTupleType>(std::declval<PtrNamedTupleType>()))>::NamedTupleType;
'@

# std::declval lives in <utility>.
Edit-Source $viewT "#include <type_traits>`n" "#include <type_traits>`n#include <utility>`n"
Edit-Source $processedT "#include <type_traits>`n" "#include <type_traits>`n#include <utility>`n"

# reflect-cpp includes <expected> whenever the header exists. In C++20 mode MSVC's
# <expected> is empty and prints warning STL4038 on every include, which no compiler
# option silences. Only include it where it has content; reflect-cpp already checks
# __cpp_lib_expected before it uses std::expected.
$parserExpected = Join-Path $DepsDir 'reflect-cpp\include\rfl\parsing\ParserExpected.hpp'
Edit-Source $parserExpected "#if __has_include(<expected>)`n" "#if __has_include(<expected>) && __cplusplus >= 202302L`n"

New-Item -ItemType File -Force $stamp | Out-Null
Write-Host 'fetch_deps: done'
