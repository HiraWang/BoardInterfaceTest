#include "core/test_runner.h"

#include <initializer_list>

#include "core/protocol.h"

namespace bt {

const char* ToString(Iface i) {
    switch (i) {
        case Iface::I2C:
            return "i2c";
        case Iface::RS485:
            return "rs485";
        case Iface::USB:
            return "usb";
    }
    return "?";
}

const char* ToString(Outcome o) {
    switch (o) {
        case Outcome::Pass:
            return "PASS";
        case Outcome::Fail:
            return "FAIL";
        case Outcome::Skip:
            return "SKIP";
    }
    return "?";
}

TestRunner::TestRunner(DeviceNode& arduino, DeviceNode& dut, TestOptions options, Logger log)
    : arduino_(arduino), dut_(dut), opt_(std::move(options)), log_(std::move(log)), rng_(opt_.seed) {}

// ---------------------------------------------------------------------------
// helpers
// ---------------------------------------------------------------------------

Bytes TestRunner::RandomBytes(size_t len) {
    std::uniform_int_distribution<int> byte(0, 255);
    Bytes b(len);
    for (uint8_t& v : b) v = static_cast<uint8_t>(byte(rng_));
    return b;
}

Bytes TestRunner::RandomPayload() {
    std::uniform_int_distribution<size_t> len(1, opt_.maxPayload < 1 ? 1 : opt_.maxPayload);
    return RandomBytes(len(rng_));
}

std::vector<TestRunner::Pattern> TestRunner::Patterns() const {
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

Status TestRunner::ExpectEqual(const char* what, const Bytes& want, const Bytes& got) {
    if (want == got) return Status::Success();
    return Status::Fail(Err::Mismatch, std::string(what) + ": sent " + ToHex(want) + ", got " + ToHex(got));
}

// Prefixes an error message with where it happened; a success passes through unchanged.
static Status Annotate(Status s, const std::string& context) {
    if (!s.Ok()) s.message = context + ": " + s.message;
    return s;
}

// Every status in the list is evaluated (all commands are sent); returns the first error.
static Status FirstError(std::initializer_list<Status> list) {
    for (const Status& s : list)
        if (!s.Ok()) return s;
    return Status::Success();
}

// The four id fields joined with spaces, empty fields left out.
static std::string JoinName(const CaseId& id) {
    std::string name;
    for (const std::string* field : {&id.iface, &id.item, &id.dir, &id.setting}) {
        if (field->empty()) continue;
        if (!name.empty()) name += ' ';
        name += *field;
    }
    return name;
}

static TestResult NewResult(const CaseId& id) {
    TestResult result;
    result.id = id;
    result.name = JoinName(id);
    return result;
}

// Sets the same line settings on both RS485 boards; every command is sent, returns the first error.
static Status Rs485ConfigBoth(DeviceNode& tx, DeviceNode& rx, uint32_t baud, const std::string& format) {
    return FirstError({tx.Rs485Config(baud, format), rx.Rs485Config(baud, format)});
}

// "arduino->dut"
static std::string DirectionName(const DeviceNode& from, const DeviceNode& to) {
    return from.Label() + "->" + to.Label();
}

// Clears both boards, then runs `iteration` `count` times. Every iteration is independent of the previous result.
TestResult TestRunner::RunCase(const CaseId& id, DeviceNode& boardA, DeviceNode& boardB, int count,
                               const Iteration& iteration) {
    TestResult result = NewResult(id);
    Log("[run ] " + result.name);

    for (DeviceNode* board : {&boardA, &boardB}) {
        Status reset = board->Reset();
        if (!reset.Ok()) {
            result.outcome = Outcome::Fail;
            result.failures = 1;
            result.detail = "reset " + board->Label() + ": " + reset.Describe();
            return result;
        }
    }

    for (int i = 0; i < count; ++i) {
        ++result.iterations;
        Status status = iteration(i);
        if (!status.Ok()) {
            if (result.failures++ == 0) result.detail = "iteration " + std::to_string(i) + ": " + status.Describe();
            // A failed iteration can leave a slave half-armed; start the next one clean.
            boardA.Reset();
            boardB.Reset();
        }
    }
    result.outcome = result.failures == 0 ? Outcome::Pass : Outcome::Fail;
    return result;
}

// ---------------------------------------------------------------------------
// case groups
// ---------------------------------------------------------------------------

// Cases that share the report columns (iface, direction, setting), the two boards and the setup that runs before
// every iteration (e.g. the bus speed). Each Add() runs the case at once and appends its result.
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

    void Add(const std::string& item, int count, const Iteration& body) {
        CaseId id = columns_;
        id.item = item;
        const Iteration iteration = [&](int i) {
            if (setup_) BT_RETURN_IF_ERROR(setup_());
            return body(i);
        };
        out_.push_back(runner_.RunCase(id, boardA_, boardB_, count, iteration));
    }

    // One iteration per list item, `body` gets the item. An empty list adds no case.
    template <typename T, typename Body>
    void AddForEach(const std::string& item, const std::vector<T>& items, const Body& body) {
        if (items.empty()) return;
        Add(item, static_cast<int>(items.size()), [&](int i) { return body(items[static_cast<size_t>(i)]); });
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

Status TestRunner::I2cWriteCheck(DeviceNode& master, DeviceNode& slave, uint8_t addr, const Bytes& payload) {
    BT_RETURN_IF_ERROR(slave.I2cSlaveArm(addr));
    BT_RETURN_IF_ERROR(master.I2cMasterWrite(addr, payload));
    Result<Bytes> got = slave.I2cSlaveFetch(opt_.timeoutMs);
    if (!got.Ok()) return got.status;
    return ExpectEqual("slave received", payload, got.value);
}

Status TestRunner::I2cReadCheck(DeviceNode& master, DeviceNode& slave, uint8_t addr, const Bytes& reply) {
    BT_RETURN_IF_ERROR(slave.I2cSlaveArm(addr, reply));
    Result<Bytes> got = master.I2cMasterRead(addr, reply.size());
    if (!got.Ok()) return got.status;
    return ExpectEqual("master read", reply, got.value);
}

Status TestRunner::I2cWriteReadCheck(DeviceNode& master, DeviceNode& slave, uint8_t addr, const Bytes& written,
                                     const Bytes& reply) {
    BT_RETURN_IF_ERROR(slave.I2cSlaveArm(addr, reply));
    Result<Bytes> got = master.I2cMasterWriteRead(addr, written, reply.size());
    if (!got.Ok()) return got.status;
    BT_RETURN_IF_ERROR(ExpectEqual("master read after repeated start", reply, got.value));
    Result<Bytes> seen = slave.I2cSlaveFetch(opt_.timeoutMs);
    if (!seen.Ok()) return seen.status;
    return ExpectEqual("slave received", written, seen.value);
}

Status TestRunner::Rs485Check(DeviceNode& tx, DeviceNode& rx, const Bytes& payload) {
    BT_RETURN_IF_ERROR(rx.Rs485RxArm());
    BT_RETURN_IF_ERROR(tx.Rs485Send(payload));
    Result<Bytes> got = rx.Rs485RxFetch(opt_.timeoutMs);
    if (!got.Ok()) return got.status;
    return ExpectEqual("receiver got", payload, got.value);
}

Status TestRunner::Rs485EchoCheck(DeviceNode& tx, DeviceNode& echoer, const Bytes& payload) {
    BT_RETURN_IF_ERROR(echoer.Rs485Echo(true));
    BT_RETURN_IF_ERROR(tx.Rs485RxArm());  // armed before sending: the answer comes back immediately
    BT_RETURN_IF_ERROR(tx.Rs485Send(payload));
    Result<Bytes> got = tx.Rs485RxFetch(opt_.timeoutMs);
    if (!got.Ok()) return got.status;
    Status match = ExpectEqual("echoed (inverted) frame", InvertBits(payload), got.value);
    echoer.Rs485Echo(false);
    return match;
}

// ---------------------------------------------------------------------------
// I2C
// ---------------------------------------------------------------------------

void TestRunner::RunI2c(std::vector<TestResult>& out) {
    const I2cLink links[] = {{arduino_, dut_, opt_.dutI2cAddr}, {dut_, arduino_, opt_.arduinoI2cAddr}};

    for (const I2cLink& link : links) {
        for (size_t i = 0; i < opt_.i2cSpeeds.size(); ++i) {
            const uint32_t speed = opt_.i2cSpeeds[i];
            const Setup setSpeed = [&link, speed] {
                return FirstError({link.master.I2cSetSpeed(speed), link.slave.I2cSetSpeed(speed)});
            };
            const CaseId columns{"i2c", "", DirectionName(link.master, link.slave),
                                 "@" + std::to_string(speed / 1000) + "k"};
            CaseGroup cases(*this, out, columns, link.master, link.slave, setSpeed);

            AddI2cCasesPerSpeed(cases, link);
            if (i == 0) AddI2cCasesOnce(cases, link);  // the other speeds only repeat the speed-dependent cases
        }
    }
}

void TestRunner::AddI2cCasesPerSpeed(CaseGroup& cases, const I2cLink& link) {
    DeviceNode& master = link.master;
    DeviceNode& slave = link.slave;
    const uint8_t addr = link.slaveAddr;

    cases.Add("write", opt_.iterations, [&](int) { return I2cWriteCheck(master, slave, addr, RandomPayload()); });

    cases.Add("read", opt_.iterations, [&](int) { return I2cReadCheck(master, slave, addr, RandomPayload()); });

    cases.Add("write-read", opt_.iterations, [&](int) {
        Bytes written = RandomPayload();
        Bytes reply = RandomPayload();
        return I2cWriteReadCheck(master, slave, addr, written, reply);
    });

    cases.AddForEach("length", opt_.i2cLengths, [&](size_t len) {
        const std::string context = "length " + std::to_string(len);
        BT_RETURN_IF_ERROR(Annotate(I2cWriteCheck(master, slave, addr, RandomBytes(len)), context + " write"));
        return Annotate(I2cReadCheck(master, slave, addr, RandomBytes(len)), context + " read");
    });

    cases.AddForEach("pattern", Patterns(), [&](const Pattern& pattern) {
        BT_RETURN_IF_ERROR(Annotate(I2cWriteCheck(master, slave, addr, pattern.data), pattern.name + " write"));
        return Annotate(I2cReadCheck(master, slave, addr, pattern.data), pattern.name + " read");
    });
}

void TestRunner::AddI2cCasesOnce(CaseGroup& cases, const I2cLink& link) {
    DeviceNode& master = link.master;
    DeviceNode& slave = link.slave;
    const uint8_t addr = link.slaveAddr;
    const uint8_t absent = opt_.absentI2cAddr;

    cases.Add("nack", opt_.iterations, [&](int) {
        BT_RETURN_IF_ERROR(slave.I2cSlaveArm(addr));
        Status write = master.I2cMasterWrite(absent, RandomPayload());
        if (write.code == Err::Nack) return Status::Success();
        return Status::Fail(Err::Mismatch, "write to absent address " + proto::Addr(absent) + " expected NACK, got " +
                                               write.Describe());
    });

    // A zero-length write is an address-only probe (what an I2C scan does).
    cases.Add("probe", opt_.iterations, [&](int) {
        BT_RETURN_IF_ERROR(slave.I2cSlaveArm(addr));
        Status present = master.I2cMasterWrite(addr, Bytes{});
        if (!present.Ok()) return Annotate(present, "zero-length write to present address");
        Status missing = master.I2cMasterWrite(absent, Bytes{});
        if (missing.code != Err::Nack) {
            return Status::Fail(Err::Mismatch,
                                "zero-length write to absent address expected NACK, got " + missing.Describe());
        }
        return Status::Success();
    });

    cases.AddForEach("addr-sweep", opt_.i2cSweepAddrs, [&](uint8_t sweepAddr) {
        return Annotate(I2cWriteCheck(master, slave, sweepAddr, RandomPayload()), "address " + proto::Addr(sweepAddr));
    });

    // The slave is armed once and then hit with back-to-back writes, no re-arm in between.
    bool needArm = true;
    cases.Add("burst", opt_.burstCount, [&](int) {
        if (needArm) {
            BT_RETURN_IF_ERROR(slave.I2cSlaveArm(addr));
            needArm = false;
        }
        Bytes payload = RandomPayload();
        Status status = master.I2cMasterWrite(addr, payload);
        if (status.Ok()) {
            Result<Bytes> got = slave.I2cSlaveFetch(opt_.timeoutMs);
            if (got.Ok()) {
                status = ExpectEqual("slave received", payload, got.value);
            } else {
                status = got.status;
            }
        }
        if (!status.Ok()) needArm = true;  // RunCase resets the boards after a failure
        return status;
    });
}

// ---------------------------------------------------------------------------
// RS485
// ---------------------------------------------------------------------------

void TestRunner::RunRs485(std::vector<TestResult>& out) {
    const Rs485Link links[] = {{arduino_, dut_}, {dut_, arduino_}};
    for (const Rs485Link& link : links) AddRs485Cases(out, link);
}

void TestRunner::AddRs485Cases(std::vector<TestResult>& out, const Rs485Link& link) {
    DeviceNode& tx = link.tx;
    DeviceNode& rx = link.rx;
    const std::string dir = DirectionName(tx, rx);

    // ---- baud sweep
    for (uint32_t baud : opt_.rs485Bauds) {
        CaseGroup sweep(*this, out, {"rs485", "", dir, "@" + std::to_string(baud)}, tx, rx,
                        [&, baud] { return Rs485ConfigBoth(tx, rx, baud, proto::kRs485DefaultFormat); });
        sweep.Add("send", opt_.iterations, [&](int) { return Rs485Check(tx, rx, RandomPayload()); });
    }

    // ---- everything else runs at opt_.rs485Baud
    const CaseId columns{"rs485", "", dir, "@" + std::to_string(opt_.rs485Baud)};
    CaseGroup cases(*this, out, columns, tx, rx,
                    [&] { return Rs485ConfigBoth(tx, rx, opt_.rs485Baud, proto::kRs485DefaultFormat); });
    CaseGroup casesWithOwnSetup(*this, out, columns, tx, rx);  // the line settings are what these cases test

    cases.AddForEach("length", opt_.rs485Lengths, [&](size_t len) {
        return Annotate(Rs485Check(tx, rx, RandomBytes(len)), "length " + std::to_string(len));
    });

    cases.AddForEach("pattern", Patterns(),
                     [&](const Pattern& pattern) { return Annotate(Rs485Check(tx, rx, pattern.data), pattern.name); });

    casesWithOwnSetup.AddForEach("format", opt_.rs485Formats, [&](const std::string& format) {
        const std::string context = "format " + format;
        BT_RETURN_IF_ERROR(Annotate(Rs485ConfigBoth(tx, rx, opt_.rs485Baud, format), context));
        return Annotate(Rs485Check(tx, rx, RandomPayload()), context);
    });

    // Request / response: the far end answers by itself as soon as the frame arrives (turnaround).
    cases.Add("echo", opt_.iterations, [&](int) { return Rs485EchoCheck(tx, rx, RandomPayload()); });

    // Negative control: with different baud rates the data must NOT arrive intact.
    // If it does, the test setup cannot see errors and every PASS above means nothing.
    const uint32_t wrongBaud = opt_.rs485Baud == 9600 ? 19200 : 9600;
    casesWithOwnSetup.Add("baud-mismatch", opt_.iterations, [&](int) {
        BT_RETURN_IF_ERROR(FirstError({tx.Rs485Config(opt_.rs485Baud), rx.Rs485Config(wrongBaud)}));
        Bytes payload = RandomPayload();
        BT_RETURN_IF_ERROR(rx.Rs485RxArm());
        BT_RETURN_IF_ERROR(tx.Rs485Send(payload));
        Result<Bytes> got = rx.Rs485RxFetch(opt_.timeoutMs);
        if (!got.Ok()) {
            if (got.status.code == Err::Timeout) return Status::Success();  // nothing arrived: expected
            return got.status;
        }
        if (got.value == payload) {
            return Status::Fail(Err::Mismatch,
                                "frame arrived intact although the baud rates differ (negative control)");
        }
        return Status::Success();
    });
}

// ---------------------------------------------------------------------------
// USB
// ---------------------------------------------------------------------------

void TestRunner::RunUsb(std::vector<TestResult>& out) {
    TestResult result = NewResult({"usb", "", "", ""});
    result.outcome = Outcome::Skip;
    result.detail = dut_.UsbSelfTest().Describe();
    out.push_back(result);
}

// ---------------------------------------------------------------------------

std::vector<TestResult> TestRunner::Run(const std::vector<Iface>& interfaces) {
    std::vector<TestResult> out;

    for (DeviceNode* board : {&arduino_, &dut_}) {
        Result<std::string> reply = board->Ping();
        TestResult result = NewResult({"ping", "", board->Label(), ""});
        result.iterations = 1;
        if (reply.Ok()) {
            result.detail = reply.value;
        } else {
            result.outcome = Outcome::Fail;
            result.failures = 1;
            result.detail = reply.status.Describe();
        }
        out.push_back(result);
        if (!reply.Ok()) return out;  // no point testing interfaces on a board that does not answer
    }

    for (Iface i : interfaces) {
        switch (i) {
            case Iface::I2C:
                RunI2c(out);
                break;
            case Iface::RS485:
                RunRs485(out);
                break;
            case Iface::USB:
                RunUsb(out);
                break;
        }
    }
    return out;
}

}  // namespace bt
