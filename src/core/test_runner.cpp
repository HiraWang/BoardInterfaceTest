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

std::vector<std::pair<std::string, Bytes>> TestRunner::patterns() const {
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

static Status annotate(Status s, const std::string& context) {
    if (!s.ok()) s.message = context + ": " + s.message;
    return s;
}

static Status firstError(std::initializer_list<Status> list) {
    for (const Status& s : list)
        if (!s.ok()) return s;
    return Status::success();
}

// Clears both boards, then runs `iteration` `count` times. Every iteration is independent of the previous result.
static std::string joinName(const CaseId& id) {
    std::string s;
    for (const std::string* p : {&id.iface, &id.item, &id.dir, &id.setting}) {
        if (p->empty()) continue;
        if (!s.empty()) s += ' ';
        s += *p;
    }
    return s;
}

TestResult TestRunner::runCase(const CaseId& id, DeviceNode& a, DeviceNode& b, int count, const Iteration& iteration) {
    TestResult res;
    res.id = id;
    res.name = joinName(id);
    log("[run ] " + res.name);

    for (DeviceNode* n : {&a, &b}) {
        Status s = n->reset();
        if (!s.ok()) {
            res.outcome = Outcome::Fail;
            res.failures = 1;
            res.detail = "reset " + n->label() + ": " + s.describe();
            return res;
        }
    }

    for (int i = 0; i < count; ++i) {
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

// ---------------------------------------------------------------------------
// single exchanges
// ---------------------------------------------------------------------------

Status TestRunner::i2cWriteCheck(DeviceNode& m, DeviceNode& s, uint8_t addr, const Bytes& payload) {
    BT_RETURN_IF_ERROR(s.i2cSlaveArm(addr));
    BT_RETURN_IF_ERROR(m.i2cMasterWrite(addr, payload));
    auto got = s.i2cSlaveFetch(opt_.timeoutMs);
    if (!got.ok()) return got.status;
    return expectEqual("slave received", payload, got.value);
}

Status TestRunner::i2cReadCheck(DeviceNode& m, DeviceNode& s, uint8_t addr, const Bytes& reply) {
    BT_RETURN_IF_ERROR(s.i2cSlaveArm(addr, reply));
    auto got = m.i2cMasterRead(addr, reply.size());
    if (!got.ok()) return got.status;
    return expectEqual("master read", reply, got.value);
}

Status TestRunner::i2cWriteReadCheck(DeviceNode& m, DeviceNode& s, uint8_t addr, const Bytes& written,
                                     const Bytes& reply) {
    BT_RETURN_IF_ERROR(s.i2cSlaveArm(addr, reply));
    auto got = m.i2cMasterWriteRead(addr, written, reply.size());
    if (!got.ok()) return got.status;
    BT_RETURN_IF_ERROR(expectEqual("master read after repeated start", reply, got.value));
    auto seen = s.i2cSlaveFetch(opt_.timeoutMs);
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
    Bytes want(payload);
    for (auto& b : want) b = static_cast<uint8_t>(~b);
    Status st = expectEqual("echoed (inverted) frame", want, got.value);
    echoer.rs485Echo(false);
    return st;
}

// ---------------------------------------------------------------------------
// I2C
// ---------------------------------------------------------------------------

void TestRunner::runI2c(std::vector<TestResult>& out) {
    struct Dir {
        DeviceNode* master;
        DeviceNode* slave;
        uint8_t slaveAddr;
    };
    const Dir dirs[] = {{&arduino_, &dut_, opt_.dutI2cAddr}, {&dut_, &arduino_, opt_.arduinoI2cAddr}};
    const auto pats = patterns();

    for (const Dir& d : dirs) {
        DeviceNode& m = *d.master;
        DeviceNode& s = *d.slave;
        const uint8_t addr = d.slaveAddr;
        const std::string dir = m.label() + "->" + s.label();
        bool firstSpeed = true;

        for (uint32_t speed : opt_.i2cSpeeds) {
            const std::string tag = "@" + std::to_string(speed / 1000) + "k";
            auto setSpeed = [&]() { return firstError({m.i2cSetSpeed(speed), s.i2cSetSpeed(speed)}); };
            auto add = [&](const std::string& what, int count, const Iteration& it) {
                out.push_back(runCase({"i2c", what, dir, tag}, m, s, count, it));
            };

            // ---- run at every speed
            add("write", opt_.iterations, [&](int) {
                Status st = setSpeed();
                if (!st.ok()) return st;
                return i2cWriteCheck(m, s, addr, randomPayload());
            });

            add("read", opt_.iterations, [&](int) {
                Status st = setSpeed();
                if (!st.ok()) return st;
                return i2cReadCheck(m, s, addr, randomPayload());
            });

            add("write-read", opt_.iterations, [&](int) {
                Status st = setSpeed();
                if (!st.ok()) return st;
                Bytes written = randomPayload();
                Bytes reply = randomPayload();
                return i2cWriteReadCheck(m, s, addr, written, reply);
            });

            if (!opt_.i2cLengths.empty()) {
                add("length", static_cast<int>(opt_.i2cLengths.size()), [&](int i) {
                    Status st = setSpeed();
                    if (!st.ok()) return st;
                    const size_t len = opt_.i2cLengths[static_cast<size_t>(i)];
                    const std::string ctx = "length " + std::to_string(len);
                    st = i2cWriteCheck(m, s, addr, randomBytes(len));
                    if (!st.ok()) return annotate(st, ctx + " write");
                    st = i2cReadCheck(m, s, addr, randomBytes(len));
                    return annotate(st, ctx + " read");
                });
            }

            add("pattern", static_cast<int>(pats.size()), [&](int i) {
                Status st = setSpeed();
                if (!st.ok()) return st;
                const auto& p = pats[static_cast<size_t>(i)];
                st = i2cWriteCheck(m, s, addr, p.second);
                if (!st.ok()) return annotate(st, p.first + " write");
                st = i2cReadCheck(m, s, addr, p.second);
                return annotate(st, p.first + " read");
            });

            // ---- once per direction (at the first speed)
            if (firstSpeed) {
                add("nack", opt_.iterations, [&](int) {
                    Status st = setSpeed();
                    if (!st.ok()) return st;
                    st = s.i2cSlaveArm(addr);
                    if (!st.ok()) return st;
                    Status w = m.i2cMasterWrite(opt_.absentI2cAddr, randomPayload());
                    if (w.code == Err::Nack) return Status::success();
                    return Status::fail(Err::Mismatch, "write to absent address " + proto::addr(opt_.absentI2cAddr) +
                                                           " expected NACK, got " + w.describe());
                });

                add("probe", opt_.iterations, [&](int) {
                    Status st = setSpeed();
                    if (!st.ok()) return st;
                    st = s.i2cSlaveArm(addr);
                    if (!st.ok()) return st;
                    // zero-length write = address-only probe (what an I2C scan does)
                    Status present = m.i2cMasterWrite(addr, Bytes{});
                    if (!present.ok()) return annotate(present, "zero-length write to present address");
                    Status absent = m.i2cMasterWrite(opt_.absentI2cAddr, Bytes{});
                    if (absent.code != Err::Nack) {
                        return Status::fail(Err::Mismatch, "zero-length write to absent address expected NACK, got " +
                                                               absent.describe());
                    }
                    return Status::success();
                });

                if (!opt_.i2cSweepAddrs.empty()) {
                    add("addr-sweep", static_cast<int>(opt_.i2cSweepAddrs.size()), [&](int i) {
                        Status st = setSpeed();
                        if (!st.ok()) return st;
                        const uint8_t a = opt_.i2cSweepAddrs[static_cast<size_t>(i)];
                        return annotate(i2cWriteCheck(m, s, a, randomPayload()), "address " + proto::addr(a));
                    });
                }

                // The slave is armed once and then hit with back-to-back writes, no re-arm in between.
                bool needArm = true;
                add("burst", opt_.burstCount, [&](int) {
                    Status st = setSpeed();
                    if (!st.ok()) return st;
                    if (needArm) {
                        st = s.i2cSlaveArm(addr);
                        if (!st.ok()) return st;
                        needArm = false;
                    }
                    Bytes payload = randomPayload();
                    st = m.i2cMasterWrite(addr, payload);
                    if (st.ok()) {
                        auto got = s.i2cSlaveFetch(opt_.timeoutMs);
                        st = got.ok() ? expectEqual("slave received", payload, got.value) : got.status;
                    }
                    if (!st.ok()) needArm = true;  // runCase resets the boards after a failure
                    return st;
                });
            }
            firstSpeed = false;
        }
    }
}

// ---------------------------------------------------------------------------
// RS485
// ---------------------------------------------------------------------------

void TestRunner::runRs485(std::vector<TestResult>& out) {
    struct Dir {
        DeviceNode* tx;
        DeviceNode* rx;
    };
    const Dir dirs[] = {{&arduino_, &dut_}, {&dut_, &arduino_}};
    const auto pats = patterns();

    for (const Dir& d : dirs) {
        DeviceNode& tx = *d.tx;
        DeviceNode& rx = *d.rx;
        const std::string dir = tx.label() + "->" + rx.label();
        auto setup = [&](uint32_t baud, const std::string& format) {
            return firstError({tx.rs485Config(baud, format), rx.rs485Config(baud, format)});
        };
        auto add = [&](const std::string& what, const std::string& tag, int count, const Iteration& it) {
            out.push_back(runCase({"rs485", what, dir, tag}, tx, rx, count, it));
        };

        for (uint32_t baud : opt_.rs485Bauds) {
            add("send", "@" + std::to_string(baud), opt_.iterations, [&](int) {
                Status st = setup(baud, proto::kRs485DefaultFormat);
                if (!st.ok()) return st;
                return rs485Check(tx, rx, randomPayload());
            });
        }

        const std::string tag = "@" + std::to_string(opt_.rs485Baud);

        if (!opt_.rs485Lengths.empty()) {
            add("length", tag, static_cast<int>(opt_.rs485Lengths.size()), [&](int i) {
                Status st = setup(opt_.rs485Baud, proto::kRs485DefaultFormat);
                if (!st.ok()) return st;
                const size_t len = opt_.rs485Lengths[static_cast<size_t>(i)];
                return annotate(rs485Check(tx, rx, randomBytes(len)), "length " + std::to_string(len));
            });
        }

        add("pattern", tag, static_cast<int>(pats.size()), [&](int i) {
            Status st = setup(opt_.rs485Baud, proto::kRs485DefaultFormat);
            if (!st.ok()) return st;
            const auto& p = pats[static_cast<size_t>(i)];
            return annotate(rs485Check(tx, rx, p.second), p.first);
        });

        if (!opt_.rs485Formats.empty()) {
            add("format", tag, static_cast<int>(opt_.rs485Formats.size()), [&](int i) {
                const std::string& fmt = opt_.rs485Formats[static_cast<size_t>(i)];
                Status st = setup(opt_.rs485Baud, fmt);
                if (!st.ok()) return annotate(st, "format " + fmt);
                return annotate(rs485Check(tx, rx, randomPayload()), "format " + fmt);
            });
        }

        // Request / response: the far end answers by itself as soon as the frame arrives (turnaround).
        add("echo", tag, opt_.iterations, [&](int) {
            Status st = setup(opt_.rs485Baud, proto::kRs485DefaultFormat);
            if (!st.ok()) return st;
            return rs485EchoCheck(tx, rx, randomPayload());
        });

        // Negative control: with different baud rates the data must NOT arrive intact.
        // If it does, the test setup cannot see errors and every PASS above means nothing.
        const uint32_t wrongBaud = opt_.rs485Baud == 9600 ? 19200 : 9600;
        add("baud-mismatch", tag, opt_.iterations, [&](int) {
            Status st = firstError({tx.rs485Config(opt_.rs485Baud), rx.rs485Config(wrongBaud)});
            if (!st.ok()) return st;
            Bytes payload = randomPayload();
            st = rx.rs485RxArm();
            if (!st.ok()) return st;
            st = tx.rs485Send(payload);
            if (!st.ok()) return st;
            auto got = rx.rs485RxFetch(opt_.timeoutMs);
            if (!got.ok()) return got.status.code == Err::Timeout ? Status::success() : got.status;
            if (got.value == payload) {
                return Status::fail(Err::Mismatch,
                                    "frame arrived intact although the baud rates differ (negative control)");
            }
            return Status::success();
        });
    }
}

// ---------------------------------------------------------------------------
// USB
// ---------------------------------------------------------------------------

void TestRunner::runUsb(std::vector<TestResult>& out) {
    TestResult r;
    r.id = {"usb", "", "", ""};
    r.name = joinName(r.id);
    r.outcome = Outcome::Skip;
    r.detail = dut_.usbSelfTest().describe();
    out.push_back(r);
}

// ---------------------------------------------------------------------------

std::vector<TestResult> TestRunner::run(const std::vector<Iface>& interfaces) {
    std::vector<TestResult> out;

    for (DeviceNode* n : {&arduino_, &dut_}) {
        auto p = n->ping();
        TestResult r;
        r.id = {"ping", "", n->label(), ""};
        r.name = joinName(r.id);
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
        case Iface::I2C: runI2c(out); break;
        case Iface::RS485: runRs485(out); break;
        case Iface::USB: runUsb(out); break;
        }
    }
    return out;
}

}  // namespace bt
