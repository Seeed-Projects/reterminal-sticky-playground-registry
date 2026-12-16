#pragma once

#include <string>
#include <vector>

#include "esp_err.h"

// Durable small records on the internal `userdata` partition
// (docs/ARCHITECTURE_PLAN.md §3.5). LittleFS keeps its own metadata safe across
// power loss; write_atomic() keeps each record's contents safe on top of that.
namespace pip::storage {

// Mounts `userdata` (LittleFS) at /data, formatting it when it holds no valid
// file system (the first boot after the partition table changed).
esp_err_t mount_userdata();

// Writes a record so that a reset at any moment leaves at least one complete
// copy: the new contents go to <name>.tmp and are synced, the current file
// becomes <name>.bak, then <name>.tmp is renamed into place.
esp_err_t write_atomic(const char *name, const std::string &contents);

// Writes a record that must win over the copies already there, whatever
// their sequence numbers (a restored backup): write_atomic(), then the
// previous copy (<name>.bak) is removed. A reset in between can leave the
// old copy winning; the restore can then simply be repeated.
esp_err_t replace(const char *name, const std::string &contents);

// Every stored copy of a record, in the order <name>, <name>.tmp, <name>.bak;
// missing copies are empty strings. The caller picks the newest valid one.
std::vector<std::string> read_copies(const char *name);

// Appends `text` to a plain file (not a record: no copies), synced before it
// returns. LittleFS keeps the file whole across a reset; the append itself
// may be lost. For logs that test builds keep.
esp_err_t append(const char *name, const std::string &text);

// The full path of a file in userdata, for reading a log too long for a record.
std::string path_for(const char *name);

void log_usage();

}  // namespace pip::storage
