#include "core/line_channel.h"

#include <chrono>

#include "core/protocol.h"

namespace bt {

using Clock = std::chrono::steady_clock;

LineChannel::LineChannel(std::unique_ptr<ITransport> transport) : transport_(std::move(transport)) {}

Result<std::string> LineChannel::readLine(int timeoutMs) {
    const auto deadline = Clock::now() + std::chrono::milliseconds(timeoutMs);
    for (;;) {
        // Hand out a complete, non-empty line if we already have one.
        size_t nl;
        while ((nl = rx_.find('\n')) != std::string::npos) {
            std::string line = rx_.substr(0, nl);
            rx_.erase(0, nl + 1);
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
            if (!line.empty()) return Result<std::string>::success(std::move(line));
        }

        auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
        if (left <= 0) return Result<std::string>::fail(Err::Timeout, "no reply from " + name());

        uint8_t buf[256];
        auto r = transport_->read(buf, sizeof(buf), static_cast<int>(left));
        if (!r.ok()) return Result<std::string>::fail(r.status);
        rx_.append(reinterpret_cast<const char*>(buf), r.value);
    }
}

Result<std::string> LineChannel::transact(const std::string& cmd, int timeoutMs) {
    using R = Result<std::string>;

    transport_->discardInput();  // drop boot banners / stale replies
    rx_.clear();

    if (trace_) trace_("TX", cmd);
    const std::string line = cmd + "\n";
    Status w = transport_->write(reinterpret_cast<const uint8_t*>(line.data()), line.size());
    if (!w.ok()) return R::fail(w);

    auto reply = readLine(timeoutMs);
    if (!reply.ok()) return reply;
    const std::string& text = reply.value;
    if (trace_) trace_("RX", text);

    if (text == "OK") return R::success("");
    if (text.starts_with("OK ")) return R::success(text.substr(3));

    if (text == "ERR" || text.starts_with("ERR ")) {
        std::string rest = text.size() > 4 ? text.substr(4) : "";
        std::string code = rest.substr(0, rest.find(' '));
        if (code == proto::errcode::kNack) return R::fail(Err::Nack, rest);
        if (code == proto::errcode::kTimeout) return R::fail(Err::Timeout, rest);
        return R::fail(Err::Device, rest);
    }
    return R::fail(Err::Protocol, "unexpected reply: " + text);
}

}  // namespace bt
