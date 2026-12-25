#pragma once
#include "NetworkClient.h"

constexpr int HTTP_CODE_OK = 200;

class HTTPClient {
 public:
  bool begin(NetworkClient& client, String host, uint16_t port, String uri = "/") {
    client_ = &client;
    request_ = {"", host.c_str(), uri.c_str(), "", port, {}};
    return true;
  }
  void addHeader(const String& name, const String& value) { request_.headers[name.c_str()] = value.c_str(); }
  void setReuse(bool) {}
  void setConnectTimeout(int32_t) {}
  void setTimeout(uint16_t) {}
  int GET() { return send("GET", ""); }
  int POST(uint8_t* body, size_t size) { return send("POST", std::string(reinterpret_cast<char*>(body), size)); }
  String getString() {
    String text = client_->data.c_str();
    client_->data.clear();
    return text;
  }
  int getSize() { return size_; }
  NetworkClient& getStream() { return *client_; }
  void end() {
    client_->data.clear();
    client_->open = false;
  }

 private:
  int send(const char* method, const std::string& body) {
    request_.method = method;
    request_.body = body;
    fake::requests.push_back(request_);
    fake::HttpResponse response = fake::server ? fake::server(request_) : fake::HttpResponse{-1, "", -1, false};
    client_->data = response.body;
    client_->open = response.stalls;
    size_ = response.size >= 0 ? response.size : (int)response.body.size();
    return response.status;
  }
  NetworkClient* client_ = nullptr;
  fake::HttpRequest request_;
  int size_ = 0;
};
