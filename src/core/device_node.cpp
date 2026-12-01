#include "core/device_node.h"

#include "core/protocol.h"

namespace bt {

DeviceNode::DeviceNode(std::string label, std::unique_ptr<LineChannel> channel)
    : label_(std::move(label)), channel_(std::move(channel)) {}

Result<std::string> DeviceNode::Raw(const std::string& command, int extraTimeoutMs) {
    return channel_->Transact(command, cmdTimeoutMs_ + extraTimeoutMs);
}

Result<Bytes> DeviceNode::ToBytes(const Result<std::string>& r) {
    if (!r.Ok()) return Result<Bytes>::Fail(r.status);
    Bytes b;
    if (!FromHex(r.value, b)) return Result<Bytes>::Fail(Err::Protocol, "bad hex payload: " + r.value);
    return Result<Bytes>::Success(std::move(b));
}

Result<std::string> DeviceNode::Ping() { return Raw(proto::Ping()); }
Status DeviceNode::Reset() { return Raw(proto::Reset()).status; }

Status DeviceNode::I2cSetSpeed(uint32_t hz) { return Raw(proto::I2cSpeed(hz)).status; }
Status DeviceNode::I2cSlaveArm(uint8_t addr7, const Bytes& readReply) {
    return Raw(proto::I2cSlaveArm(addr7, readReply)).status;
}
Result<Bytes> DeviceNode::I2cSlaveFetch(int timeoutMs) {
    return ToBytes(Raw(proto::I2cSlaveFetch(timeoutMs), timeoutMs));
}
Status DeviceNode::I2cMasterWrite(uint8_t addr7, const Bytes& data) {
    return Raw(proto::I2cMasterWrite(addr7, data)).status;
}
Result<Bytes> DeviceNode::I2cMasterRead(uint8_t addr7, size_t len) {
    return ToBytes(Raw(proto::I2cMasterRead(addr7, len)));
}

Result<Bytes> DeviceNode::I2cMasterWriteRead(uint8_t addr7, const Bytes& data, size_t readLen) {
    return ToBytes(Raw(proto::I2cMasterWriteRead(addr7, data, readLen)));
}

Status DeviceNode::Rs485Config(uint32_t baud, const std::string& format) {
    return Raw(proto::Rs485Config(baud, format)).status;
}
Status DeviceNode::Rs485Echo(bool on) { return Raw(proto::Rs485Echo(on)).status; }
Status DeviceNode::Rs485RxArm() { return Raw(proto::Rs485RxArm()).status; }
Status DeviceNode::Rs485Send(const Bytes& data) { return Raw(proto::Rs485Send(data)).status; }
Result<Bytes> DeviceNode::Rs485RxFetch(int timeoutMs) {
    return ToBytes(Raw(proto::Rs485RxFetch(timeoutMs), timeoutMs));
}

Status DeviceNode::UsbSelfTest() {
    return Status::Fail(Err::NotSupported, "USB test is not defined yet (see docs/OPEN_ITEMS.md)");
}

}  // namespace bt
