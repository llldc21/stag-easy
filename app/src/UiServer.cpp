#include "UiServer.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <array>
#include <cstring>
#include <fstream>
#include <sstream>

namespace {

std::string mimeType(const std::filesystem::path& path) {
  const std::string ext = path.extension().string();
  if (ext == ".html") return "text/html; charset=utf-8";
  if (ext == ".js") return "text/javascript; charset=utf-8";
  if (ext == ".css") return "text/css; charset=utf-8";
  if (ext == ".json") return "application/json";
  if (ext == ".svg") return "image/svg+xml";
  if (ext == ".png") return "image/png";
  if (ext == ".woff2") return "font/woff2";
  return "application/octet-stream";
}

std::string urlDecode(std::string text) {
  std::string out;
  for (std::size_t i = 0; i < text.size(); ++i) {
    if (text[i] == '%' && i + 2 < text.size()) {
      const int value = std::stoi(text.substr(i + 1, 2), nullptr, 16);
      out.push_back(static_cast<char>(value));
      i += 2;
    } else if (text[i] == '?') {
      break;
    } else {
      out.push_back(text[i]);
    }
  }
  return out;
}

} // namespace

UiServer::~UiServer() { stop(); }

bool UiServer::start(const std::filesystem::path& root, std::string& error) {
  stop();
  root_ = root;
  listenFd_ = ::socket(AF_INET, SOCK_STREAM, 0);
  if (listenFd_ < 0) {
    error = "cannot create UI socket";
    return false;
  }
  int yes = 1;
  ::setsockopt(listenFd_, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  address.sin_port = 0;
  if (::bind(listenFd_, reinterpret_cast<sockaddr*>(&address), sizeof(address)) != 0) {
    error = "cannot bind UI server";
    ::close(listenFd_);
    listenFd_ = -1;
    return false;
  }
  socklen_t length = sizeof(address);
  ::getsockname(listenFd_, reinterpret_cast<sockaddr*>(&address), &length);
  port_ = ntohs(address.sin_port);
  if (::listen(listenFd_, 16) != 0) {
    error = "cannot listen on UI server";
    ::close(listenFd_);
    listenFd_ = -1;
    return false;
  }
  running_.store(true);
  thread_ = std::thread([this] { run(); });
  return true;
}

void UiServer::stop() {
  running_.store(false);
  if (listenFd_ >= 0) {
    ::shutdown(listenFd_, SHUT_RDWR);
    ::close(listenFd_);
    listenFd_ = -1;
  }
  if (thread_.joinable()) {
    thread_.join();
  }
}

std::string UiServer::url() const {
  return "http://127.0.0.1:" + std::to_string(port_) + "/index.html";
}

void UiServer::run() {
  while (running_.load()) {
    const int client = ::accept(listenFd_, nullptr, nullptr);
    if (client < 0) {
      if (!running_.load()) {
        break;
      }
      continue;
    }

    std::array<char, 8192> request{};
    const ssize_t received = ::recv(client, request.data(), request.size() - 1, 0);
    std::string response;
    if (received > 0) {
      request[received] = '\0';
      std::istringstream line(std::string(request.data()));
      std::string method;
      std::string target;
      line >> method >> target;
      std::string path = urlDecode(target);
      if (path.empty() || path == "/") {
        path = "/index.html";
      }
      const auto root = std::filesystem::weakly_canonical(root_);
      const auto file = std::filesystem::weakly_canonical(root_ / path.substr(1));
      if (method == "GET" && file.string().rfind(root.string(), 0) == 0 &&
          std::filesystem::is_regular_file(file)) {
        std::ifstream input(file, std::ios::binary);
        std::ostringstream body;
        body << input.rdbuf();
        const std::string content = body.str();
        response = "HTTP/1.1 200 OK\r\nContent-Type: " + mimeType(file) +
                   "\r\nContent-Length: " + std::to_string(content.size()) +
                   "\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n" + content;
      }
    }
    if (response.empty()) {
      const std::string body = "not found";
      response = "HTTP/1.1 404 Not Found\r\nContent-Type: text/plain\r\nContent-Length: " +
                 std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
    }
    ::send(client, response.data(), response.size(), 0);
    ::close(client);
  }
}
