// Which graphics backend the game draws with, and what happens when one does not work (docs/options.md,
// "Graphics backend"). The setting is Settings::backend (key backend=); this file turns it into the order aurora
// tries, explains the outcome in the log and in the settings screen, and handles a graphics failure after start-up.
#pragma once

#include <aurora/aurora.h>

#include <string>

namespace swvpc {

// Before aurora_initialize: sets cfg.desiredBackend / backendOrder / adapterFilter from the setting (nullBackend:
// --null, the Dawn Null backend as before), and reads what earlier starts left (backend_auto_avoid=, the start
// marker). iniPath: the settings file (the start marker sits next to it).
void backend_prepare(AuroraConfig& cfg, bool nullBackend, const std::string& iniPath);
// Every message of aurora's log callback: follows the backend attempts and their reasons; a fatal message (device
// lost, a WebGPU error, an aurora assertion) ends the program here with a log line, a dialog on Windows (not with
// SWV_NO_DIALOG) and exit status 4, instead of an abort.
void backend_on_log(AuroraLogLevel level, const char* module, const std::string& message);
// After aurora_initialize: logs the outcome ("[display] backend: ..."). When no backend could be started it says
// so (dialog on Windows) and ends the program with exit status 4.
void backend_started(const AuroraInfo& info, const std::string& adapter);
// Every presented frame: at frame 600 the start counts as good (the start marker is removed).
void backend_frame(unsigned frame);
// A normal exit: removes the start marker.
void backend_clean_exit();

// The settings screen's row.
bool backend_choosable();          // more than one backend in this build (Windows)
std::string backend_row_text();    // the setting and, after it, what this run uses
std::string backend_help();
void backend_change(int dir);      // next / previous value; also forgets backend_auto_avoid

}  // namespace swvpc
