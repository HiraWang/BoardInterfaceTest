#include "core/line_channel.h"

#include <chrono>

#include "core/protocol.h"

namespace bt {

LineChannel::LineChannel(std::unique_ptr<ITransport> transport) : transport_(std::move(transport)) {}

Result<std::string> LineChannel::ReadLine(int timeoutMs) {
    const std::chrono::steady_clock::time_point deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    for (;;) {
        // Hand out a complete, non-empty line if we already have one.
        size_t nl;
        while ((nl = rx_.find('\n')) != std::string::npos) {
            std::string line = rx_.substr(0, nl);
            rx_.erase(0, nl + 1);
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
            if (!line.empty()) return Result<std::string>::Success(std::move(line));
        }

        const std::chrono::milliseconds left =
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
        if (left.count() <= 0) return Result<std::string>::Fail(Err::Timeout, "no reply from " + Name());

        uint8_t buf[256];
        Result<size_t> r = transport_->Read(buf, sizeof(buf), static_cast<int>(left.count()));
        if (!r.Ok()) return Result<std::string>::Fail(r.status);
        rx_.append(reinterpret_cast<const char*>(buf), r.value);
    }
}

Result<std::string> LineChannel::Transact(const std::string& cmd, int timeoutMs) {
    transport_->DiscardInput();  // drop boot banners / stale replies
    rx_.clear();

    if (trace_) trace_("TX", cmd);
    const std::string line = cmd + "\n";
    Status w = transport_->Write(reinterpret_cast<const uint8_t*>(line.data()), line.size());
    if (!w.Ok()) return Result<std::string>::Fail(w);

    Result<std::string> reply = ReadLine(timeoutMs);
    if (!reply.Ok()) return reply;
    const std::string& text = reply.value;
    if (trace_) trace_("RX", text);

    if (text == "OK") return Result<std::string>::Success("");
    if (text.starts_with("OK ")) return Result<std::string>::Success(text.substr(3));

    if (text == "ERR" || text.starts_with("ERR ")) {
        std::string rest = text.size() > 4 ? text.substr(4) : "";
        std::string code = rest.substr(0, rest.find(' '));
        if (code == proto::errcode::kNack) return Result<std::string>::Fail(Err::Nack, rest);
        if (code == proto::errcode::kTimeout) return Result<std::string>::Fail(Err::Timeout, rest);
        return Result<std::string>::Fail(Err::Device, rest);
    }
    return Result<std::string>::Fail(Err::Protocol, "unexpected reply: " + text);
}

}  // namespace bt
