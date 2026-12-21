#pragma once

#include <string>
#include <utility>

namespace bt {

enum class Err {
    Ok = 0,
    Timeout,       // no complete reply within the time limit
    Protocol,      // reply frame is malformed (CRC, length, address, SEQ ...)
    Io,            // transport (serial port) failure
    NotSupported,  // feature not available on this platform
    Device,        // main board answered with STATUS != OK
    Config         // test configuration file is invalid
};

inline const char* ToString(Err e) {
    switch (e) {
        case Err::Ok:
            return "OK";
        case Err::Timeout:
            return "TIMEOUT";
        case Err::Protocol:
            return "PROTOCOL";
        case Err::Io:
            return "IO";
        case Err::NotSupported:
            return "NOT_SUPPORTED";
        case Err::Device:
            return "DEVICE";
        case Err::Config:
            return "CONFIG";
    }
    return "?";
}

struct Status {
    Err code = Err::Ok;
    std::string message;

    bool Ok() const { return code == Err::Ok; }

    static Status Success() { return Status{}; }
    static Status Fail(Err c, std::string msg = {}) {
        Status s;
        s.code = c;
        s.message = std::move(msg);
        return s;
    }

    std::string Describe() const {
        if (Ok()) return "OK";
        std::string text = ToString(code);
        if (!message.empty()) text += ": " + message;
        return text;
    }
};

template <typename T>
struct Result {
    Status status;
    T value{};

    bool Ok() const { return status.Ok(); }

    static Result Success(T v) {
        Result r;
        r.value = std::move(v);
        return r;
    }
    static Result Fail(Status s) {
        Result r;
        r.status = std::move(s);
        return r;
    }
    static Result Fail(Err code, std::string message = {}) { return Fail(Status::Fail(code, std::move(message))); }
};

}  // namespace bt
