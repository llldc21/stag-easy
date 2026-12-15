#pragma once

#include <filesystem>
#include <string>

namespace stag::io {

std::string timestampNow();

bool readFile(const std::filesystem::path& path, std::string& out, std::string& error);

// Writes to a temporary file in the same directory, fsyncs, then renames.
// Never leaves a half-written target.
bool writeAtomic(const std::filesystem::path& path, const std::string& content, std::string& error);

// Copies path to path + suffix. Returns the backup path in out.
bool backupFile(const std::filesystem::path& path, const std::string& suffix,
                std::filesystem::path& out, std::string& error);

} // namespace stag::io
