#include "core/line_channel.h"

#include <chrono>

#include "core/protocol.h"

namespace bt {

using Clock = std::chrono::steady_clock;

LineChannel::LineChannel(std::unique_ptr<ITransport> transport) : transport_(std::move(transport)) {}

Result<std::string> LineChannel::ReadLine(int timeoutMs) {
    const auto deadline = Clock::now() + std::chrono::milliseconds(timeoutMs);
    for (;;) {
        // Hand out a complete, non-empty line if we already have one.
        size_t nl;
        while ((nl = rx_.find('\n')) != std::string::npos) {
            std::string line = rx_.substr(0, nl);
            rx_.erase(0, nl + 1);
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
            if (!line.empty()) return Result<std::string>::Success(std::move(line));
        }

        auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
        if (left <= 0) return Result<std::string>::Fail(Err::Timeout, "no reply from " + Name());

        uint8_t buf[256];
        auto r = transport_->Read(buf, sizeof(buf), static_cast<int>(left));
        if (!r.Ok()) return Result<std::string>::Fail(r.status);
        rx_.append(reinterpret_cast<const char*>(buf), r.value);
    }
}

Result<std::string> LineChannel::Transact(const std::string& cmd, int timeoutMs) {
    using R = Result<std::string>;

    transport_->DiscardInput();  // drop boot banners / stale replies
    rx_.clear();

    if (trace_) trace_("TX", cmd);
    const std::string line = cmd + "\n";
    Status w = transport_->Write(reinterpret_cast<const uint8_t*>(line.data()), line.size());
    if (!w.Ok()) return R::Fail(w);

    auto reply = ReadLine(timeoutMs);
    if (!reply.Ok()) return reply;
    const std::string& text = reply.value;
    if (trace_) trace_("RX", text);

    if (text == "OK") return R::Success("");
    if (text.starts_with("OK ")) return R::Success(text.substr(3));

    if (text == "ERR" || text.starts_with("ERR ")) {
        std::string rest = text.size() > 4 ? text.substr(4) : "";
        std::string code = rest.substr(0, rest.find(' '));
        if (code == proto::errcode::kNack) return R::Fail(Err::Nack, rest);
        if (code == proto::errcode::kTimeout) return R::Fail(Err::Timeout, rest);
        return R::Fail(Err::Device, rest);
    }
    return R::Fail(Err::Protocol, "unexpected reply: " + text);
}

}  // namespace bt
