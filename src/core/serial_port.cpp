#include "core/serial_port.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>

#ifdef _WIN32

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace bt {

struct SerialPort::Impl {
    HANDLE handle = INVALID_HANDLE_VALUE;
    int currentTimeoutMs = -1;
};

// System message as UTF-8 (the CLI switches the console to UTF-8, a localized ANSI text would be garbled).
static std::string LastErrorText(DWORD err) {
    wchar_t* buf = nullptr;
    DWORD n =
        FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                       nullptr, err, 0, reinterpret_cast<LPWSTR>(&buf), 0, nullptr);
    std::string s = "error " + std::to_string(err);
    if (n != 0 && buf != nullptr) {
        int size = WideCharToMultiByte(CP_UTF8, 0, buf, static_cast<int>(n), nullptr, 0, nullptr, nullptr);
        if (size > 0) {
            s.assign(static_cast<size_t>(size), '\0');
            WideCharToMultiByte(CP_UTF8, 0, buf, static_cast<int>(n), s.data(), size, nullptr, nullptr);
        }
    }
    if (buf != nullptr) LocalFree(buf);
    while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ')) s.pop_back();
    return s;
}

SerialPort::SerialPort() : impl_(new Impl) {}

SerialPort::~SerialPort() {
    if (impl_ && impl_->handle != INVALID_HANDLE_VALUE) CloseHandle(impl_->handle);
}

Result<std::unique_ptr<SerialPort>> SerialPort::Open(const SerialConfig& cfg) {
    std::string path = cfg.port;
    if (!path.starts_with("\\\\.\\")) path = "\\\\.\\" + path;  // needed for COM10+

    HANDLE h = CreateFileA(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        return Result<std::unique_ptr<SerialPort>>::Fail(
            Err::Io, "cannot open " + cfg.port + ": " + LastErrorText(GetLastError()));
    }

    DCB dcb{};
    dcb.DCBlength = sizeof(dcb);
    if (!GetCommState(h, &dcb)) {
        DWORD e = GetLastError();
        CloseHandle(h);
        return Result<std::unique_ptr<SerialPort>>::Fail(Err::Io, "GetCommState: " + LastErrorText(e));
    }
    dcb.BaudRate = cfg.baud;
    dcb.ByteSize = 8;
    dcb.Parity = NOPARITY;
    dcb.StopBits = ONESTOPBIT;
    dcb.fBinary = TRUE;
    dcb.fParity = FALSE;
    dcb.fOutxCtsFlow = FALSE;
    dcb.fOutxDsrFlow = FALSE;
    dcb.fDtrControl = cfg.dtr ? DTR_CONTROL_ENABLE : DTR_CONTROL_DISABLE;
    dcb.fRtsControl = cfg.rts ? RTS_CONTROL_ENABLE : RTS_CONTROL_DISABLE;
    dcb.fOutX = FALSE;
    dcb.fInX = FALSE;
    dcb.fNull = FALSE;
    dcb.fAbortOnError = FALSE;
    if (!SetCommState(h, &dcb)) {
        DWORD e = GetLastError();
        CloseHandle(h);
        return Result<std::unique_ptr<SerialPort>>::Fail(Err::Io, "SetCommState: " + LastErrorText(e));
    }
    SetupComm(h, 4096, 4096);

    PurgeComm(h, PURGE_RXCLEAR | PURGE_TXCLEAR);

    std::unique_ptr<SerialPort> p(new SerialPort);
    p->impl_->handle = h;
    return Result<std::unique_ptr<SerialPort>>::Success(std::move(p));
}

std::vector<std::string> SerialPort::ListPorts() {
    std::vector<std::string> ports;
    std::vector<char> buf(65536);
    DWORD n = 0;
    while ((n = QueryDosDeviceA(nullptr, buf.data(), static_cast<DWORD>(buf.size()))) == 0) {
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || buf.size() > (1u << 24)) return ports;
        buf.resize(buf.size() * 2);
    }
    for (const char* p = buf.data(); *p != '\0'; p += std::strlen(p) + 1) {
        if (std::strncmp(p, "COM", 3) == 0 && std::isdigit(static_cast<unsigned char>(p[3]))) ports.emplace_back(p);
    }
    std::sort(ports.begin(), ports.end(), [](const std::string& a, const std::string& b) {
        return std::atoi(a.c_str() + 3) < std::atoi(b.c_str() + 3);
    });
    return ports;
}

Status SerialPort::Write(const uint8_t* data, size_t len) {
    size_t sent = 0;
    while (sent < len) {
        DWORD n = 0;
        if (!WriteFile(impl_->handle, data + sent, static_cast<DWORD>(len - sent), &n, nullptr)) {
            return Status::Fail(Err::Io, "WriteFile: " + LastErrorText(GetLastError()));
        }
        if (n == 0) return Status::Fail(Err::Io, "WriteFile wrote 0 bytes");
        sent += n;
    }
    return Status::Success();
}

Result<size_t> SerialPort::Read(uint8_t* buf, size_t maxLen, int timeoutMs) {
    if (timeoutMs < 1) timeoutMs = 1;
    if (timeoutMs != impl_->currentTimeoutMs) {
        // Documented Win32 combination: return as soon as one byte is available, give up after the constant.
        COMMTIMEOUTS to{};
        to.ReadIntervalTimeout = MAXDWORD;
        to.ReadTotalTimeoutMultiplier = MAXDWORD;
        to.ReadTotalTimeoutConstant = static_cast<DWORD>(timeoutMs);
        to.WriteTotalTimeoutConstant = 1000;
        if (!SetCommTimeouts(impl_->handle, &to)) {
            return Result<size_t>::Fail(Err::Io, "SetCommTimeouts: " + LastErrorText(GetLastError()));
        }
        impl_->currentTimeoutMs = timeoutMs;
    }
    DWORD n = 0;
    if (!ReadFile(impl_->handle, buf, static_cast<DWORD>(maxLen), &n, nullptr)) {
        return Result<size_t>::Fail(Err::Io, "ReadFile: " + LastErrorText(GetLastError()));
    }
    return Result<size_t>::Success(static_cast<size_t>(n));
}

void SerialPort::DiscardInput() { PurgeComm(impl_->handle, PURGE_RXCLEAR); }

}  // namespace bt

#else  // ---------------- non-Windows: build-only stub ----------------

namespace bt {

struct SerialPort::Impl {};

SerialPort::SerialPort() : impl_(new Impl) {}
SerialPort::~SerialPort() = default;

Result<std::unique_ptr<SerialPort>> SerialPort::Open(const SerialConfig&) {
    return Result<std::unique_ptr<SerialPort>>::Fail(Err::NotSupported, "serial port is only implemented for Windows");
}

std::vector<std::string> SerialPort::ListPorts() { return {}; }
Result<size_t> SerialPort::Read(uint8_t*, size_t, int) { return Result<size_t>::Fail(Err::NotSupported); }
void SerialPort::DiscardInput() {}

}  // namespace bt

#endif
