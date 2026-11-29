// The log file (docs/options.md, "Log file"): stderr is copied to a file for the whole run. See pc_log.cpp.
#pragma once

#include <string>

namespace swvpc {

// Starts copying stderr to `path` (the previous file becomes NAME.1.log). Returns the path, or "" if the file
// cannot be written (the run goes on without a file; a line on stderr says why).
std::string log_start(const std::string& path);
// The file of this run ("" without one).
const std::string& log_path();
// Writes out what is still in transit. Call right before the process ends.
void log_finish();

}  // namespace swvpc
