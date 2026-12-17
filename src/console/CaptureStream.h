// An Arduino `Stream` in front of the library's `TextOut` (agent/TextOut.h): the other way round
// from `src/console/StreamOut.h`, and for the other direction of the same seam.
//
// Every report of `ConsoleHost` takes a `Stream&` (src/console/Console.h), because the console
// writes to the serial port. When MeshMaster asks what that console would print (task p1.31-88),
// the same functions are called with this instead - so there is one copy of every report and the
// bytes the server is sent are the bytes the port would have carried, by construction and not by a
// promise.
//
// It reads nothing: `available()` is 0 and `read()` and `peek()` are -1. Board-only, because
// `Stream` is Arduino's.

#pragma once

#include <Stream.h>

#include <cstddef>
#include <cstdint>

#include <agent/TextOut.h>

namespace mm {

class CaptureStream : public Stream {
 public:
  explicit CaptureStream(TextOut& out) : out_(out) {}

  // Nothing is typed into a capture.
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }

  using Print::write;
  size_t write(uint8_t b) override {
    const char c = static_cast<char>(b);
    out_.write(&c, 1);
    return 1;
  }
  size_t write(const uint8_t* data, size_t len) override {
    if (data != nullptr && len > 0) out_.write(reinterpret_cast<const char*>(data), len);
    return len;
  }

 private:
  TextOut& out_;
};

}  // namespace mm
