# Downloads the native third-party sources for the Visual Studio solution (BuildingApp.sln):
# reflect-cpp and Catch2, at the versions pinned below, into build\deps.
# Run automatically by vs\reflectcpp.vcxproj before compiling; does nothing when up to date.
# The sources are used exactly as downloaded; nothing is patched.
# Needs git on PATH.
param(
  [string]$DepsDir = (Join-Path $PSScriptRoot '..\build\deps')
)
$ErrorActionPreference = 'Stop'

# reflect-cpp is pinned to a commit on its main branch, not to a release: the newest
# release (v0.27.1) does not compile with MSVC 14.5x (Visual Studio 2026, error C3539 in
# rfl/view_t.hpp). The fix (#794, 2026-11-22) is on main but not released yet.
# Change this to the release tag once one contains it.
$ReflectCppRef = 'aaa991b54d21a5715f3fca0f58cb0ef66b208908'
$Catch2Ref = 'v3.9.1'

$stamp = Join-Path $DepsDir ".stamp-reflectcpp-$($ReflectCppRef.Substring(0, 7))-catch2-$Catch2Ref"
if (Test-Path $stamp) { exit 0 }

if (-not (Get-Command git -ErrorAction SilentlyContinue)) {
  throw 'fetch_deps: git was not found on PATH. Install Git for Windows and build again.'
}

New-Item -ItemType Directory -Force $DepsDir | Out-Null
Get-ChildItem $DepsDir -Filter '.stamp-*' -Force | Remove-Item -Force

# Fetches one revision (a tag or a full commit hash) without history.
function Get-Source([string]$name, [string]$url, [string]$ref) {
  $target = Join-Path $DepsDir $name
  if (Test-Path $target) { Remove-Item $target -Recurse -Force }
  Write-Host "fetch_deps: fetching $name $ref"
  git -c init.defaultBranch=main init --quiet $target
  git -C $target -c core.autocrlf=false fetch --quiet --depth 1 $url $ref
  if ($LASTEXITCODE -ne 0) { throw "fetch_deps: git fetch of $name $ref failed (exit code $LASTEXITCODE)." }
  git -C $target -c advice.detachedHead=false -c core.autocrlf=false checkout --quiet FETCH_HEAD
  if ($LASTEXITCODE -ne 0) { throw "fetch_deps: git checkout of $name $ref failed (exit code $LASTEXITCODE)." }
}

Get-Source 'reflect-cpp' 'https://github.com/getml/reflect-cpp.git' $ReflectCppRef
Get-Source 'Catch2' 'https://github.com/catchorg/Catch2.git' $Catch2Ref

New-Item -ItemType File -Force $stamp | Out-Null
Write-Host 'fetch_deps: done'
