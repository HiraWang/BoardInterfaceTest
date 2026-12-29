#pragma once

// Debug log of one QC run: the settings, every frame with its time and decoded fields, the operator's answers and the
// result of every item. It is meant for finding out why a result differs from the collaborator's Python tester; the
// verdict is given by the reports (report.h).
// Every line is written to the file at once, so the log survives a crash.

#include <chrono>
#include <ctime>
#include <fstream>
#include <string>

#include "core/connection.h"
#include "core/frame.h"
#include "core/qc_runner.h"
#include "core/report.h"
#include "core/status.h"
#include "core/test_config.h"

namespace bt {

struct RunLogInfo {
    std::string program;     // "boardtest"
    std::string configPath;  // UTF-8
    Connection conn;
    bool simulated = false;
    std::time_t startedAt = 0;
};

// Without an open file (Open() failed) nothing is logged; Ask() still asks.
class RunLog {
public:
    // Creates the file and writes the settings. `options` must stay valid until Close().
    Status Open(const std::string& path, const RunLogInfo& info, const TestConfig& config, const RunOptions& options);

    // To be called from RunOptions::onItemStart, MainBoard::Trace and QcRunner::Logger.
    void StartItem(size_t index, const TestItem& item);
    void AddFrame(const std::string& dir, const Bytes& frame);
    void EndItem(const ItemResult& result);

    // Calls `prompt` and logs the question, the answer and how long it took.
    bool Ask(const QcRunner::Prompt& prompt, const ItemId& id, const std::string& question);

    // Writes the verdict and closes the file. Fails when any part of the log could not be written. A log without the
    // verdict at its end belongs to a run that did not finish.
    Status Close(const ReportTable& table);

private:
    void Write(const std::string& line);        // as is
    void WriteEvent(const std::string& event);  // with the time in front
    void WriteTx(const Bytes& frame);
    void WriteRx(const Bytes& frame);
    // A request that got nothing back leaves no RX frame; says so in the log.
    void NoteMissingReply();

    std::ofstream file_;
    std::string path_;
    const RunOptions* options_ = nullptr;
    std::chrono::steady_clock::time_point openedAt_;
    std::chrono::steady_clock::time_point sentAt_;
    Request request_;  // the last one sent
    bool waitingForReply_ = false;
};

}  // namespace bt
