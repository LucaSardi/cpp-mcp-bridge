// The Visual Studio solution builds Catch2 from its single-file distribution
// (extras/catch_amalgamated.*); this header maps the regular include onto it.
// Third-party code: compiler and code-analysis warnings are off while it is read.
#pragma once
#if defined(_MSC_VER)
#  include <codeanalysis/warnings.h>
#  pragma warning(push, 0)
#  pragma warning(disable : ALL_CODE_ANALYSIS_WARNINGS)
#endif
#include <catch_amalgamated.hpp>
#if defined(_MSC_VER)
#  pragma warning(pop)
#endif
