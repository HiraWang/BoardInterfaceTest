#pragma once

#include <string>
#include <utility>

namespace bt {

enum class Err {
    Ok = 0,
    Timeout,       // no reply / no data within the time limit
    Nack,          // I2C address or data was not acknowledged
    Protocol,      // reply could not be parsed
    Io,            // transport (serial port) failure
    Mismatch,      // data received differs from data sent
    NotSupported,  // feature not implemented / not defined yet
    Device         // device answered "ERR <something else>"
};

inline const char* toString(Err e) {
    switch (e) {
        case Err::Ok:
            return "OK";
        case Err::Timeout:
            return "TIMEOUT";
        case Err::Nack:
            return "NACK";
        case Err::Protocol:
            return "PROTOCOL";
        case Err::Io:
            return "IO";
        case Err::Mismatch:
            return "MISMATCH";
        case Err::NotSupported:
            return "NOT_SUPPORTED";
        case Err::Device:
            return "DEVICE";
    }
    return "?";
}

struct Status {
    Err code = Err::Ok;
    std::string message;

    bool ok() const { return code == Err::Ok; }
    explicit operator bool() const { return ok(); }

    static Status success() { return Status{}; }
    static Status fail(Err c, std::string msg = {}) {
        Status s;
        s.code = c;
        s.message = std::move(msg);
        return s;
    }

    std::string describe() const {
        if (ok()) return "OK";
        return message.empty() ? std::string(toString(code)) : std::string(toString(code)) + ": " + message;
    }
};

template <typename T>
struct Result {
    Status status;
    T value{};

    bool ok() const { return status.ok(); }
    explicit operator bool() const { return ok(); }

    static Result success(T v) {
        Result r;
        r.value = std::move(v);
        return r;
    }
    static Result fail(Status s) {
        Result r;
        r.status = std::move(s);
        return r;
    }
};

}  // namespace bt
