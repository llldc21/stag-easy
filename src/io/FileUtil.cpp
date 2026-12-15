#include "io/FileUtil.hpp"

#include <fcntl.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <ctime>
#include <fstream>
#include <sstream>
#include <system_error>

namespace stag::io {

namespace {

std::string errorString(const char* what) {
  return std::string(what) + ": " + std::strerror(errno);
}

} // namespace

std::string timestampNow() {
  const std::time_t now = std::time(nullptr);
  std::tm local{};
  localtime_r(&now, &local);
  char buffer[32];
  std::strftime(buffer, sizeof(buffer), "%Y%m%d-%H%M%S", &local);
  return buffer;
}

bool readFile(const std::filesystem::path& path, std::string& out, std::string& error) {
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    error = "cannot open " + path.string();
    return false;
  }
  std::ostringstream stream;
  stream << file.rdbuf();
  out = stream.str();
  error.clear();
  return true;
}

bool writeAtomic(const std::filesystem::path& path, const std::string& content,
                 std::string& error) {
  std::error_code ec;
  if (path.has_parent_path()) {
    std::filesystem::create_directories(path.parent_path(), ec);
    if (ec) {
      error = "cannot create directory " + path.parent_path().string() + ": " + ec.message();
      return false;
    }
  }
  const std::filesystem::path tmp =
      path.string() + ".tmp-" + std::to_string(static_cast<long>(::getpid()));
  const int fd = ::open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd < 0) {
    error = errorString("open");
    return false;
  }
  std::size_t written = 0;
  while (written < content.size()) {
    const ssize_t n = ::write(fd, content.data() + written, content.size() - written);
    if (n < 0) {
      if (errno == EINTR) {
        continue;
      }
      error = errorString("write");
      ::close(fd);
      ::unlink(tmp.c_str());
      return false;
    }
    written += static_cast<std::size_t>(n);
  }
  if (::fsync(fd) != 0) {
    error = errorString("fsync");
    ::close(fd);
    ::unlink(tmp.c_str());
    return false;
  }
  if (::close(fd) != 0) {
    error = errorString("close");
    ::unlink(tmp.c_str());
    return false;
  }
  if (::rename(tmp.c_str(), path.c_str()) != 0) {
    error = errorString("rename");
    ::unlink(tmp.c_str());
    return false;
  }
  error.clear();
  return true;
}

bool backupFile(const std::filesystem::path& path, const std::string& suffix,
                std::filesystem::path& out, std::string& error) {
  std::error_code ec;
  out = std::filesystem::path(path.string() + suffix);
  std::filesystem::copy_file(path, out, std::filesystem::copy_options::overwrite_existing, ec);
  if (ec) {
    error = "cannot back up " + path.string() + ": " + ec.message();
    return false;
  }
  error.clear();
  return true;
}

} // namespace stag::io
