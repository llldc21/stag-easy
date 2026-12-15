#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <string>
#include <thread>

// Serves the bundled UI over 127.0.0.1 so WKWebView gets a real origin (module
// scripts, storage and the JS bridge behave as in a browser).
class UiServer {
public:
  UiServer() = default;
  ~UiServer();
  UiServer(const UiServer&) = delete;
  UiServer& operator=(const UiServer&) = delete;

  bool start(const std::filesystem::path& root, std::string& error);
  void stop();

  int port() const { return port_; }
  std::string url() const;

private:
  void run();

  int listenFd_ = -1;
  int port_ = 0;
  std::atomic<bool> running_{false};
  std::thread thread_;
  std::filesystem::path root_;
};
