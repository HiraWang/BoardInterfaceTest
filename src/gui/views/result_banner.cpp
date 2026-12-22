#include "gui/views/result_banner.h"

#include "gui/widgets/color.h"

namespace bt::gui {

ResultBanner::ResultBanner(QWidget* parent) : QLabel(parent) {
    setObjectName("resultBanner");
    setAlignment(Qt::AlignCenter);
    setFixedHeight(64);
    QFont large = font();
    large.setPointSize(24);
    large.setBold(true);
    setFont(large);
    ShowReady();
}

void ResultBanner::Show(const QString& text, const char* fill, const char* color) {
    setText(text);
    setStyleSheet(
        QString("background: %1; color: %2; border: 2px solid %3; border-radius: 10px;").arg(fill, color, kColorBlack));
}

void ResultBanner::SetSimulated(bool simulated) { simulated_ = simulated; }

QString ResultBanner::Prefix() const { return simulated_ ? "模擬 " : ""; }

void ResultBanner::ShowReady() { Show(Prefix() + "READY", kColorSkipFill, kColorBlack); }

void ResultBanner::ShowRunning(int done, int total) {
    Show(Prefix() + QString("TESTING... (%1 / %2)").arg(done).arg(total), kColorRunningFill, kColorRunningText);
}

void ResultBanner::ShowResult(const ReportTable& table) {
    const QString text = QString::fromStdString(VerdictText(table, simulated_));
    switch (table.verdict) {
        case Verdict::Pass:
            Show(text, kColorPass, kColorWhite);
            break;
        case Verdict::Fail:
            Show(text, kColorFail, kColorWhite);
            break;
        case Verdict::Incomplete:
            Show(text, kColorRunningFill, kColorRunningText);
            break;
    }
}

}  // namespace bt::gui
