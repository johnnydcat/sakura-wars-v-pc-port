// File names in the port's own code (src/main) are UTF-8 on every system: the shared helpers of
// platform/include/swv/u8path.h (Windows: UTF-16 at the API, long paths), under the names src/main uses.
#pragma once

#include "swv/u8path.h"

namespace swvpc::ufs {
using swv::upath::env;
using swv::upath::exists;
using swv::upath::file_size;
using swv::upath::fopen;
using swv::upath::is_dir;
using swv::upath::path;
using swv::upath::remove;
using swv::upath::rename;
using swv::upath::str;
}  // namespace swvpc::ufs
