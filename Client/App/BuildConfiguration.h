#pragma once

// Which build this is, in one place. Debug builds also show developer information: the draw calls in the F7 band and
// the result screen's record saving and saved line.
namespace build_configuration
{
#if defined(_DEBUG)
    inline constexpr bool IsDebug = true;
#else
    inline constexpr bool IsDebug = false;
#endif
} // namespace build_configuration
