#include "core/test_runner.h"

#include <initializer_list>

#include "core/protocol.h"

namespace bt {

const char* toString(Iface i) {
    switch (i) {
    case Iface::I2C: return "i2c";
    case Iface::RS485: return "rs485";
    case Iface::USB: return "usb";
    }
    return "?";
}

const char* toString(Outcome o) {
    switch (o) {
    case Outcome::Pass: return "PASS";
    case Outcome::Fail: return "FAIL";
    case Outcome::Skip: return "SKIP";
    }
    return "?";
}

TestRunner::TestRunner(DeviceNode& arduino, DeviceNode& dut, TestOptions options, Logger log)
    : arduino_(arduino), dut_(dut), opt_(std::move(options)), log_(std::move(log)), rng_(opt_.seed) {}

// ---------------------------------------------------------------------------
// helpers
// ---------------------------------------------------------------------------

Bytes TestRunner::randomBytes(size_t len) {
    std::uniform_int_distribution<int> byte(0, 255);
    Bytes b(len);
    for (auto& v : b) v = static_cast<uint8_t>(byte(rng_));
    return b;
}

Bytes TestRunner::randomPayload() {
    std::uniform_int_distribution<size_t> len(1, opt_.maxPayload < 1 ? 1 : opt_.maxPayload);
    return randomBytes(len(rng_));
}

std::vector<TestRunner::Pattern> TestRunner::patterns() const {
    const size_t n = opt_.patternLen < 1 ? 1 : opt_.patternLen;
    Bytes inc(n), walk1(n), walk0(n);
    for (size_t i = 0; i < n; ++i) {
        inc[i] = static_cast<uint8_t>(i);
        walk1[i] = static_cast<uint8_t>(1u << (i % 8));
        walk0[i] = static_cast<uint8_t>(~(1u << (i % 8)));
    }
    return {{"all-00", Bytes(n, 0x00)}, {"all-FF", Bytes(n, 0xFF)}, {"0x55", Bytes(n, 0x55)}, {"0xAA", Bytes(n, 0xAA)},
            {"incrementing", inc},      {"walking-1", walk1},       {"walking-0", walk0}};
}

Status TestRunner::expectEqual(const char* what, const Bytes& want, const Bytes& got) {
    if (want == got) return Status::success();
    return Status::fail(Err::Mismatch, std::string(what) + ": sent " + toHex(want) + ", got " + toHex(got));
}

// Prefixes an error message with where it happened; a success passes through unchanged.
static Status annotate(Status s, const std::string& context) {
    if (!s.ok()) s.message = context + ": " + s.message;
    return s;
}

// Every status in the list is evaluated (all commands are sent); returns the first error.
static Status firstError(std::initializer_list<Status> list) {
    for (const Status& s : list)
        if (!s.ok()) return s;
    return Status::success();
}

// The four id fields joined with spaces, empty fields left out.
static std::string joinName(const CaseId& id) {
    std::string name;
    for (const std::string* field : {&id.iface, &id.item, &id.dir, &id.setting}) {
        if (field->empty()) continue;
        if (!name.empty()) name += ' ';
        name += *field;
    }
    return name;
}

static TestResult newResult(const CaseId& id) {
    TestResult result;
    result.id = id;
    result.name = joinName(id);
    return result;
}

// "arduino->dut"
static std::string directionName(const DeviceNode& from, const DeviceNode& to) {
    return from.label() + "->" + to.label();
}

// Clears both boards, then runs `iteration` `count` times. Every iteration is independent of the previous result.
TestResult TestRunner::runCase(const CaseId& id, DeviceNode& boardA, DeviceNode& boardB, int count,
                               const Iteration& iteration) {
    TestResult result = newResult(id);
    log("[run ] " + result.name);

    for (DeviceNode* board : {&boardA, &boardB}) {
        Status reset = board->reset();
        if (!reset.ok()) {
            result.outcome = Outcome::Fail;
            result.failures = 1;
            result.detail = "reset " + board->label() + ": " + reset.describe();
            return result;
        }
    }

    for (int i = 0; i < count; ++i) {
        ++result.iterations;
        Status status = iteration(i);
        if (!status.ok()) {
            if (result.failures++ == 0) result.detail = "iteration " + std::to_string(i) + ": " + status.describe();
            // A failed iteration can leave a slave half-armed; start the next one clean.
            boardA.reset();
            boardB.reset();
        }
    }
    result.outcome = result.failures == 0 ? Outcome::Pass : Outcome::Fail;
    return result;
}

// ---------------------------------------------------------------------------
// case groups
// ---------------------------------------------------------------------------

// Cases that share the report columns (iface, direction, setting), the two boards and the setup that runs before
// every iteration (e.g. the bus speed). Each add() runs the case at once and appends its result.
class TestRunner::CaseGroup {
public:
    CaseGroup(TestRunner& runner, std::vector<TestResult>& out, CaseId columns, DeviceNode& boardA, DeviceNode& boardB,
              Setup setup = {})
        : runner_(runner),
          out_(out),
          columns_(std::move(columns)),
          boardA_(boardA),
          boardB_(boardB),
          setup_(std::move(setup)) {}

    void add(const std::string& item, int count, const Iteration& body) {
        CaseId id = columns_;
        id.item = item;
        const Iteration iteration = [&](int i) {
            if (setup_) BT_RETURN_IF_ERROR(setup_());
            return body(i);
        };
        out_.push_back(runner_.runCase(id, boardA_, boardB_, count, iteration));
    }

    // One iteration per list item, `body` gets the item. An empty list adds no case.
    template <typename T, typename Body>
    void addForEach(const std::string& item, const std::vector<T>& items, const Body& body) {
        if (items.empty()) return;
        add(item, static_cast<int>(items.size()), [&](int i) { return body(items[static_cast<size_t>(i)]); });
    }

private:
    TestRunner& runner_;
    std::vector<TestResult>& out_;
    CaseId columns_;
    DeviceNode& boardA_;
    DeviceNode& boardB_;
    Setup setup_;
};

// ---------------------------------------------------------------------------
// single exchanges
// ---------------------------------------------------------------------------

Status TestRunner::i2cWriteCheck(DeviceNode& master, DeviceNode& slave, uint8_t addr, const Bytes& payload) {
    BT_RETURN_IF_ERROR(slave.i2cSlaveArm(addr));
    BT_RETURN_IF_ERROR(master.i2cMasterWrite(addr, payload));
    auto got = slave.i2cSlaveFetch(opt_.timeoutMs);
    if (!got.ok()) return got.status;
    return expectEqual("slave received", payload, got.value);
}

Status TestRunner::i2cReadCheck(DeviceNode& master, DeviceNode& slave, uint8_t addr, const Bytes& reply) {
    BT_RETURN_IF_ERROR(slave.i2cSlaveArm(addr, reply));
    auto got = master.i2cMasterRead(addr, reply.size());
    if (!got.ok()) return got.status;
    return expectEqual("master read", reply, got.value);
}

Status TestRunner::i2cWriteReadCheck(DeviceNode& master, DeviceNode& slave, uint8_t addr, const Bytes& written,
                                     const Bytes& reply) {
    BT_RETURN_IF_ERROR(slave.i2cSlaveArm(addr, reply));
    auto got = master.i2cMasterWriteRead(addr, written, reply.size());
    if (!got.ok()) return got.status;
    BT_RETURN_IF_ERROR(expectEqual("master read after repeated start", reply, got.value));
    auto seen = slave.i2cSlaveFetch(opt_.timeoutMs);
    if (!seen.ok()) return seen.status;
    return expectEqual("slave received", written, seen.value);
}

Status TestRunner::rs485Check(DeviceNode& tx, DeviceNode& rx, const Bytes& payload) {
    BT_RETURN_IF_ERROR(rx.rs485RxArm());
    BT_RETURN_IF_ERROR(tx.rs485Send(payload));
    auto got = rx.rs485RxFetch(opt_.timeoutMs);
    if (!got.ok()) return got.status;
    return expectEqual("receiver got", payload, got.value);
}

Status TestRunner::rs485EchoCheck(DeviceNode& tx, DeviceNode& echoer, const Bytes& payload) {
    BT_RETURN_IF_ERROR(echoer.rs485Echo(true));
    BT_RETURN_IF_ERROR(tx.rs485RxArm());  // armed before sending: the answer comes back immediately
    BT_RETURN_IF_ERROR(tx.rs485Send(payload));
    auto got = tx.rs485RxFetch(opt_.timeoutMs);
    if (!got.ok()) return got.status;
    Status match = expectEqual("echoed (inverted) frame", invertBits(payload), got.value);
    echoer.rs485Echo(false);
    return match;
}

// ---------------------------------------------------------------------------
// I2C
// ---------------------------------------------------------------------------

void TestRunner::runI2c(std::vector<TestResult>& out) {
    const I2cLink links[] = {{arduino_, dut_, opt_.dutI2cAddr}, {dut_, arduino_, opt_.arduinoI2cAddr}};

    for (const I2cLink& link : links) {
        for (size_t i = 0; i < opt_.i2cSpeeds.size(); ++i) {
            const uint32_t speed = opt_.i2cSpeeds[i];
            auto setSpeed = [&link, speed] {
                return firstError({link.master.i2cSetSpeed(speed), link.slave.i2cSetSpeed(speed)});
            };
            const CaseId columns{"i2c", "", directionName(link.master, link.slave),
                                 "@" + std::to_string(speed / 1000) + "k"};
            CaseGroup cases(*this, out, columns, link.master, link.slave, setSpeed);

            addI2cCasesPerSpeed(cases, link);
            if (i == 0) addI2cCasesOnce(cases, link);  // the other speeds only repeat the speed-dependent cases
        }
    }
}

void TestRunner::addI2cCasesPerSpeed(CaseGroup& cases, const I2cLink& link) {
    DeviceNode& master = link.master;
    DeviceNode& slave = link.slave;
    const uint8_t addr = link.slaveAddr;

    cases.add("write", opt_.iterations, [&](int) { return i2cWriteCheck(master, slave, addr, randomPayload()); });

    cases.add("read", opt_.iterations, [&](int) { return i2cReadCheck(master, slave, addr, randomPayload()); });

    cases.add("write-read", opt_.iterations, [&](int) {
        Bytes written = randomPayload();
        Bytes reply = randomPayload();
        return i2cWriteReadCheck(master, slave, addr, written, reply);
    });

    cases.addForEach("length", opt_.i2cLengths, [&](size_t len) {
        const std::string context = "length " + std::to_string(len);
        BT_RETURN_IF_ERROR(annotate(i2cWriteCheck(master, slave, addr, randomBytes(len)), context + " write"));
        return annotate(i2cReadCheck(master, slave, addr, randomBytes(len)), context + " read");
    });

    cases.addForEach("pattern", patterns(), [&](const Pattern& pattern) {
        BT_RETURN_IF_ERROR(annotate(i2cWriteCheck(master, slave, addr, pattern.data), pattern.name + " write"));
        return annotate(i2cReadCheck(master, slave, addr, pattern.data), pattern.name + " read");
    });
}

void TestRunner::addI2cCasesOnce(CaseGroup& cases, const I2cLink& link) {
    DeviceNode& master = link.master;
    DeviceNode& slave = link.slave;
    const uint8_t addr = link.slaveAddr;
    const uint8_t absent = opt_.absentI2cAddr;

    cases.add("nack", opt_.iterations, [&](int) {
        BT_RETURN_IF_ERROR(slave.i2cSlaveArm(addr));
        Status write = master.i2cMasterWrite(absent, randomPayload());
        if (write.code == Err::Nack) return Status::success();
        return Status::fail(Err::Mismatch, "write to absent address " + proto::addr(absent) + " expected NACK, got " +
                                               write.describe());
    });

    // A zero-length write is an address-only probe (what an I2C scan does).
    cases.add("probe", opt_.iterations, [&](int) {
        BT_RETURN_IF_ERROR(slave.i2cSlaveArm(addr));
        Status present = master.i2cMasterWrite(addr, Bytes{});
        if (!present.ok()) return annotate(present, "zero-length write to present address");
        Status missing = master.i2cMasterWrite(absent, Bytes{});
        if (missing.code != Err::Nack) {
            return Status::fail(Err::Mismatch,
                                "zero-length write to absent address expected NACK, got " + missing.describe());
        }
        return Status::success();
    });

    cases.addForEach("addr-sweep", opt_.i2cSweepAddrs, [&](uint8_t sweepAddr) {
        return annotate(i2cWriteCheck(master, slave, sweepAddr, randomPayload()), "address " + proto::addr(sweepAddr));
    });

    // The slave is armed once and then hit with back-to-back writes, no re-arm in between.
    bool needArm = true;
    cases.add("burst", opt_.burstCount, [&](int) {
        if (needArm) {
            BT_RETURN_IF_ERROR(slave.i2cSlaveArm(addr));
            needArm = false;
        }
        Bytes payload = randomPayload();
        Status status = master.i2cMasterWrite(addr, payload);
        if (status.ok()) {
            auto got = slave.i2cSlaveFetch(opt_.timeoutMs);
            status = got.ok() ? expectEqual("slave received", payload, got.value) : got.status;
        }
        if (!status.ok()) needArm = true;  // runCase resets the boards after a failure
        return status;
    });
}

// ---------------------------------------------------------------------------
// RS485
// ---------------------------------------------------------------------------

void TestRunner::runRs485(std::vector<TestResult>& out) {
    const Rs485Link links[] = {{arduino_, dut_}, {dut_, arduino_}};
    for (const Rs485Link& link : links) addRs485Cases(out, link);
}

void TestRunner::addRs485Cases(std::vector<TestResult>& out, const Rs485Link& link) {
    DeviceNode& tx = link.tx;
    DeviceNode& rx = link.rx;
    const std::string dir = directionName(tx, rx);
    auto configBoth = [&](uint32_t baud, const std::string& format) {
        return firstError({tx.rs485Config(baud, format), rx.rs485Config(baud, format)});
    };

    // ---- baud sweep
    for (uint32_t baud : opt_.rs485Bauds) {
        CaseGroup sweep(*this, out, {"rs485", "", dir, "@" + std::to_string(baud)}, tx, rx,
                        [&, baud] { return configBoth(baud, proto::kRs485DefaultFormat); });
        sweep.add("send", opt_.iterations, [&](int) { return rs485Check(tx, rx, randomPayload()); });
    }

    // ---- everything else runs at opt_.rs485Baud
    const CaseId columns{"rs485", "", dir, "@" + std::to_string(opt_.rs485Baud)};
    CaseGroup cases(*this, out, columns, tx, rx,
                    [&] { return configBoth(opt_.rs485Baud, proto::kRs485DefaultFormat); });
    CaseGroup casesWithOwnSetup(*this, out, columns, tx, rx);  // the line settings are what these cases test

    cases.addForEach("length", opt_.rs485Lengths, [&](size_t len) {
        return annotate(rs485Check(tx, rx, randomBytes(len)), "length " + std::to_string(len));
    });

    cases.addForEach("pattern", patterns(),
                     [&](const Pattern& pattern) { return annotate(rs485Check(tx, rx, pattern.data), pattern.name); });

    casesWithOwnSetup.addForEach("format", opt_.rs485Formats, [&](const std::string& format) {
        const std::string context = "format " + format;
        BT_RETURN_IF_ERROR(annotate(configBoth(opt_.rs485Baud, format), context));
        return annotate(rs485Check(tx, rx, randomPayload()), context);
    });

    // Request / response: the far end answers by itself as soon as the frame arrives (turnaround).
    cases.add("echo", opt_.iterations, [&](int) { return rs485EchoCheck(tx, rx, randomPayload()); });

    // Negative control: with different baud rates the data must NOT arrive intact.
    // If it does, the test setup cannot see errors and every PASS above means nothing.
    const uint32_t wrongBaud = opt_.rs485Baud == 9600 ? 19200 : 9600;
    casesWithOwnSetup.add("baud-mismatch", opt_.iterations, [&](int) {
        BT_RETURN_IF_ERROR(firstError({tx.rs485Config(opt_.rs485Baud), rx.rs485Config(wrongBaud)}));
        Bytes payload = randomPayload();
        BT_RETURN_IF_ERROR(rx.rs485RxArm());
        BT_RETURN_IF_ERROR(tx.rs485Send(payload));
        auto got = rx.rs485RxFetch(opt_.timeoutMs);
        if (!got.ok()) return got.status.code == Err::Timeout ? Status::success() : got.status;
        if (got.value == payload) {
            return Status::fail(Err::Mismatch,
                                "frame arrived intact although the baud rates differ (negative control)");
        }
        return Status::success();
    });
}

// ---------------------------------------------------------------------------
// USB
// ---------------------------------------------------------------------------

void TestRunner::runUsb(std::vector<TestResult>& out) {
    TestResult result = newResult({"usb", "", "", ""});
    result.outcome = Outcome::Skip;
    result.detail = dut_.usbSelfTest().describe();
    out.push_back(result);
}

// ---------------------------------------------------------------------------

std::vector<TestResult> TestRunner::run(const std::vector<Iface>& interfaces) {
    std::vector<TestResult> out;

    for (DeviceNode* board : {&arduino_, &dut_}) {
        auto reply = board->ping();
        TestResult result = newResult({"ping", "", board->label(), ""});
        result.iterations = 1;
        if (reply.ok()) {
            result.detail = reply.value;
        } else {
            result.outcome = Outcome::Fail;
            result.failures = 1;
            result.detail = reply.status.describe();
        }
        out.push_back(result);
        if (!reply.ok()) return out;  // no point testing interfaces on a board that does not answer
    }

    for (Iface i : interfaces) {
        switch (i) {
        case Iface::I2C: runI2c(out); break;
        case Iface::RS485: runRs485(out); break;
        case Iface::USB: runUsb(out); break;
        }
    }
    return out;
}

}  // namespace bt
