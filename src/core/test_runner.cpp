#include "core/test_runner.h"

#include "core/protocol.h"

namespace bt {

const char* toString(Iface i) {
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

const char* toString(Outcome o) {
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

Bytes TestRunner::randomPayload() {
    std::uniform_int_distribution<size_t> len(1, opt_.maxPayload);
    std::uniform_int_distribution<int> byte(0, 255);
    Bytes b(len(rng_));
    for (auto& v : b) v = static_cast<uint8_t>(byte(rng_));
    return b;
}

Status TestRunner::expectEqual(const char* what, const Bytes& want, const Bytes& got) {
    if (want == got) return Status::success();
    return Status::fail(Err::Mismatch, std::string(what) + ": sent " + toHex(want) + ", got " + toHex(got));
}

// Clears both boards, then runs `iteration` N times. Every iteration is independent.
TestResult TestRunner::runCase(const std::string& name, DeviceNode& a, DeviceNode& b, const Iteration& iteration) {
    TestResult res;
    res.name = name;
    log("[run ] " + name);

    for (DeviceNode* n : {&a, &b}) {
        Status s = n->reset();
        if (!s.ok()) {
            res.outcome = Outcome::Fail;
            res.failures = 1;
            res.detail = "reset " + n->label() + ": " + s.describe();
            return res;
        }
    }

    for (int i = 0; i < opt_.iterations; ++i) {
        ++res.iterations;
        Status s = iteration(i);
        if (!s.ok()) {
            if (res.failures++ == 0) res.detail = "iteration " + std::to_string(i) + ": " + s.describe();
            // A failed iteration can leave a slave half-armed; start the next one clean.
            a.reset();
            b.reset();
        }
    }
    res.outcome = res.failures == 0 ? Outcome::Pass : Outcome::Fail;
    return res;
}

// Fixed-width "<iface> <op> " prefix so test names line up across interfaces.
static std::string head(const char* iface, const char* op) {
    std::string s = iface;
    if (s.size() < 5) s.resize(5, ' ');
    s += ' ';
    s += op;
    if (s.size() < 12) s.resize(12, ' ');  // pad only, never truncate
    return s;
}

static Status firstError(std::initializer_list<Status> list) {
    for (const Status& s : list)
        if (!s.ok()) return s;
    return Status::success();
}

void TestRunner::runI2c(std::vector<TestResult>& out) {
    struct Dir {
        DeviceNode* master;
        DeviceNode* slave;
        uint8_t slaveAddr;
    };
    const Dir dirs[] = {{&arduino_, &dut_, opt_.dutI2cAddr}, {&dut_, &arduino_, opt_.arduinoI2cAddr}};

    for (const Dir& d : dirs) {
        const std::string dir = d.master->label() + "->" + d.slave->label();
        bool nackDone = false;

        for (uint32_t speed : opt_.i2cSpeeds) {
            const std::string tag = " @" + std::to_string(speed / 1000) + "k";
            auto setSpeed = [&]() { return firstError({d.master->i2cSetSpeed(speed), d.slave->i2cSetSpeed(speed)}); };

            out.push_back(runCase(head("i2c", "write") + dir + tag, *d.master, *d.slave, [&](int) {
                Status s = setSpeed();
                if (!s.ok()) return s;
                Bytes payload = randomPayload();
                s = d.slave->i2cSlaveArm(d.slaveAddr);
                if (!s.ok()) return s;
                s = d.master->i2cMasterWrite(d.slaveAddr, payload);
                if (!s.ok()) return s;
                auto got = d.slave->i2cSlaveFetch(opt_.timeoutMs);
                if (!got.ok()) return got.status;
                return expectEqual("slave received", payload, got.value);
            }));

            out.push_back(runCase(head("i2c", "read") + dir + tag, *d.master, *d.slave, [&](int) {
                Status s = setSpeed();
                if (!s.ok()) return s;
                Bytes reply = randomPayload();
                s = d.slave->i2cSlaveArm(d.slaveAddr, reply);
                if (!s.ok()) return s;
                auto got = d.master->i2cMasterRead(d.slaveAddr, reply.size());
                if (!got.ok()) return got.status;
                return expectEqual("master read", reply, got.value);
            }));

            if (!nackDone) {
                nackDone = true;
                out.push_back(runCase(head("i2c", "nack") + dir + tag, *d.master, *d.slave, [&](int) {
                    Status s = setSpeed();
                    if (!s.ok()) return s;
                    s = d.slave->i2cSlaveArm(d.slaveAddr);
                    if (!s.ok()) return s;
                    Status w = d.master->i2cMasterWrite(opt_.absentI2cAddr, randomPayload());
                    if (w.code == Err::Nack) return Status::success();
                    return Status::fail(Err::Mismatch, "write to absent address " + proto::addr(opt_.absentI2cAddr) +
                                                           " expected NACK, got " + w.describe());
                }));
            }
        }
    }
}

void TestRunner::runRs485(std::vector<TestResult>& out) {
    struct Dir {
        DeviceNode* tx;
        DeviceNode* rx;
    };
    const Dir dirs[] = {{&arduino_, &dut_}, {&dut_, &arduino_}};

    for (const Dir& d : dirs) {
        for (uint32_t baud : opt_.rs485Bauds) {
            const std::string name =
                head("rs485", "send") + d.tx->label() + "->" + d.rx->label() + " @" + std::to_string(baud);
            out.push_back(runCase(name, *d.tx, *d.rx, [&](int) {
                Status s = firstError({d.tx->rs485Config(baud), d.rx->rs485Config(baud)});
                if (!s.ok()) return s;
                Bytes payload = randomPayload();
                s = d.rx->rs485RxArm();
                if (!s.ok()) return s;
                s = d.tx->rs485Send(payload);
                if (!s.ok()) return s;
                auto got = d.rx->rs485RxFetch(opt_.timeoutMs);
                if (!got.ok()) return got.status;
                return expectEqual("receiver got", payload, got.value);
            }));
        }
    }
}

void TestRunner::runUsb(std::vector<TestResult>& out) {
    TestResult r;
    r.name = head("usb", "");
    r.outcome = Outcome::Skip;
    r.detail = dut_.usbSelfTest().describe();
    out.push_back(r);
}

std::vector<TestResult> TestRunner::run(const std::vector<Iface>& interfaces) {
    std::vector<TestResult> out;

    for (DeviceNode* n : {&arduino_, &dut_}) {
        auto p = n->ping();
        TestResult r;
        r.name = head("ping", "") + n->label();
        r.iterations = 1;
        if (p.ok()) {
            r.detail = p.value;
        } else {
            r.outcome = Outcome::Fail;
            r.failures = 1;
            r.detail = p.status.describe();
        }
        out.push_back(r);
        if (!p.ok()) return out;  // no point testing interfaces on a board that does not answer
    }

    for (Iface i : interfaces) {
        switch (i) {
            case Iface::I2C:
                runI2c(out);
                break;
            case Iface::RS485:
                runRs485(out);
                break;
            case Iface::USB:
                runUsb(out);
                break;
        }
    }
    return out;
}

}  // namespace bt
