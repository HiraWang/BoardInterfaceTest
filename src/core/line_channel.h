#pragma once

#include <functional>
#include <memory>
#include <string>

#include "core/status.h"
#include "core/transport.h"

namespace bt {

// Request/reply over a line oriented transport.
class LineChannel {
public:
    // dir is "TX" or "RX"
    using Trace = std::function<void(const std::string& dir, const std::string& text)>;

    explicit LineChannel(std::unique_ptr<ITransport> transport);

    void SetTrace(Trace trace) { trace_ = std::move(trace); }
    std::string Name() const { return transport_->Name(); }

    // Sends "<cmd>\n" and waits for one reply line.
    //   "OK"            -> success, value ""
    //   "OK <payload>"  -> success, value "<payload>"
    //   "ERR NACK"      -> Err::Nack,  "ERR TIMEOUT" -> Err::Timeout, other ERR -> Err::Device
    //   anything else   -> Err::Protocol; no reply in time -> Err::Timeout
    Result<std::string> Transact(const std::string& cmd, int timeoutMs);

private:
    Result<std::string> ReadLine(int timeoutMs);

    std::unique_ptr<ITransport> transport_;
    std::string rx_;
    Trace trace_;
};

}  // namespace bt
