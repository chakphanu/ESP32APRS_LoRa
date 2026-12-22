#pragma once

namespace fw::config_paths {

inline constexpr char primaryFile[] = "/default.cfg";
inline constexpr char backupFile[] = "/last.cfg";
inline constexpr char saveStageFile[] = "/last.tmp";
// The settings before a factory reset because of damaged files, for a repair by hand.
inline constexpr char brokenFile[] = "/broken.cfg";

} // namespace fw::config_paths
