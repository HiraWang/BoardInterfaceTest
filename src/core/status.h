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

inline const char* ToString(Err e) {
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

// Evaluates a Status expression and returns it from the enclosing function when it is an error.
#define BT_RETURN_IF_ERROR(expr)                 \
    do {                                         \
        ::bt::Status bt_status_ = (expr);        \
        if (!bt_status_.Ok()) return bt_status_; \
    } while (0)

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
