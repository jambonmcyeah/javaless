/*
 * Copyright (C) 2014 The Android Open Source Project
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

// The LogMessage/LogMessageData and ScopedLogSeverity portion of libbase
// logging.cpp at fef4173e19d97cd4b4fc09a06bccbf800d0d3937. The selected parser
// needs real diagnostic output and fatal CHECK behavior, not libbase's global
// logger/aborter registration, kernel logger, or host implementation of liblog.
// Android output uses the stable NDK logging API; host output goes to stderr.

#include "android-base/logging.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <string>

#if defined(__ANDROID__)
#include <android/log.h>
#include <android/set_abort_message.h>
#endif

namespace android::base {
namespace {

std::atomic<LogSeverity> minimum_severity{INFO};

const char* file_basename(const char* file) {
  const char* slash = std::strrchr(file, '/');
  return slash ? slash + 1 : file;
}

}  // namespace

class LogMessageData {
 public:
  LogMessageData(const char* file, unsigned int line, LogSeverity severity,
                 const char* tag, int error)
      : file_(file), line_(line), severity_(severity), tag_(tag), error_(error) {}

  const char* GetFile() const { return file_basename(file_); }
  unsigned int GetLineNumber() const { return line_; }
  LogSeverity GetSeverity() const { return severity_; }
  const char* GetTag() const { return tag_; }
  int GetError() const { return error_; }
  std::ostream& GetBuffer() { return buffer_; }
  std::string ToString() const { return buffer_.str(); }

 private:
  std::ostringstream buffer_;
  const char* const file_;
  const unsigned int line_;
  const LogSeverity severity_;
  const char* const tag_;
  const int error_;
};

LogMessage::LogMessage(const char* file, unsigned int line, LogId, LogSeverity severity,
                      const char* tag, int error)
    : LogMessage(file, line, severity, tag, error) {}

LogMessage::LogMessage(const char* file, unsigned int line, LogSeverity severity,
                      const char* tag, int error)
    : data_(std::make_unique<LogMessageData>(file, line, severity, tag, error)) {}

LogMessage::~LogMessage() {
  if (!ShouldLog(data_->GetSeverity(), data_->GetTag())) {
    return;
  }
  if (data_->GetError() != -1) {
    data_->GetBuffer() << ": " << std::strerror(data_->GetError());
  }
  const std::string message = data_->ToString();
  LogLine(data_->GetFile(), data_->GetLineNumber(), data_->GetSeverity(),
          data_->GetTag(), message.c_str());
  if (data_->GetSeverity() == FATAL) {
#if defined(__ANDROID__)
    android_set_abort_message(message.c_str());
#endif
    std::abort();
  }
}

std::ostream& LogMessage::stream() { return data_->GetBuffer(); }

void LogMessage::LogLine(const char* file, unsigned int line, LogSeverity severity,
                        const char* tag, const char* message) {
#if defined(__ANDROID__)
  static constexpr int priorities[] = {
      ANDROID_LOG_VERBOSE, ANDROID_LOG_DEBUG, ANDROID_LOG_INFO, ANDROID_LOG_WARN,
      ANDROID_LOG_ERROR, ANDROID_LOG_FATAL, ANDROID_LOG_FATAL};
  __android_log_print(priorities[severity], tag ? tag : "JavalessDex", "%s:%u %s",
                      file, line, message);
#else
  std::fprintf(stderr, "%s %s:%u %s\n", tag ? tag : "JavalessDex", file, line, message);
  std::fflush(stderr);
#endif
}

LogSeverity GetMinimumLogSeverity() { return minimum_severity.load(std::memory_order_relaxed); }

LogSeverity SetMinimumLogSeverity(LogSeverity severity) {
  return minimum_severity.exchange(severity, std::memory_order_relaxed);
}

bool ShouldLog(LogSeverity severity, const char*) {
  return severity == FATAL || severity >= GetMinimumLogSeverity();
}

ScopedLogSeverity::ScopedLogSeverity(LogSeverity severity)
    : old_(SetMinimumLogSeverity(severity)) {}

ScopedLogSeverity::~ScopedLogSeverity() { SetMinimumLogSeverity(old_); }

}  // namespace android::base
