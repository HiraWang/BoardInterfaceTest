#include "core/device_node.h"

#include "core/protocol.h"

namespace bt {

DeviceNode::DeviceNode(std::string label, std::unique_ptr<LineChannel> channel)
    : label_(std::move(label)), channel_(std::move(channel)) {}

Result<std::string> DeviceNode::raw(const std::string& command, int extraTimeoutMs) {
    return channel_->transact(command, cmdTimeoutMs_ + extraTimeoutMs);
}

Result<Bytes> DeviceNode::toBytes(const Result<std::string>& r) {
    if (!r.ok()) return Result<Bytes>::fail(r.status);
    Bytes b;
    if (!fromHex(r.value, b)) return Result<Bytes>::fail(Err::Protocol, "bad hex payload: " + r.value);
    return Result<Bytes>::success(std::move(b));
}

Result<std::string> DeviceNode::ping() { return raw(proto::ping()); }
Status DeviceNode::reset() { return raw(proto::reset()).status; }

Status DeviceNode::i2cSetSpeed(uint32_t hz) { return raw(proto::i2cSpeed(hz)).status; }
Status DeviceNode::i2cSlaveArm(uint8_t addr7, const Bytes& readReply) {
    return raw(proto::i2cSlaveArm(addr7, readReply)).status;
}
Result<Bytes> DeviceNode::i2cSlaveFetch(int timeoutMs) {
    return toBytes(raw(proto::i2cSlaveFetch(timeoutMs), timeoutMs));
}
Status DeviceNode::i2cMasterWrite(uint8_t addr7, const Bytes& data) {
    return raw(proto::i2cMasterWrite(addr7, data)).status;
}
Result<Bytes> DeviceNode::i2cMasterRead(uint8_t addr7, size_t len) {
    return toBytes(raw(proto::i2cMasterRead(addr7, len)));
}

Result<Bytes> DeviceNode::i2cMasterWriteRead(uint8_t addr7, const Bytes& data, size_t readLen) {
    return toBytes(raw(proto::i2cMasterWriteRead(addr7, data, readLen)));
}

Status DeviceNode::rs485Config(uint32_t baud, const std::string& format) {
    return raw(proto::rs485Config(baud, format)).status;
}
Status DeviceNode::rs485Echo(bool on) { return raw(proto::rs485Echo(on)).status; }
Status DeviceNode::rs485RxArm() { return raw(proto::rs485RxArm()).status; }
Status DeviceNode::rs485Send(const Bytes& data) { return raw(proto::rs485Send(data)).status; }
Result<Bytes> DeviceNode::rs485RxFetch(int timeoutMs) {
    return toBytes(raw(proto::rs485RxFetch(timeoutMs), timeoutMs));
}

Status DeviceNode::usbSelfTest() {
    return Status::fail(Err::NotSupported, "USB test is not defined yet (see docs/OPEN_ITEMS.md)");
}

}  // namespace bt
