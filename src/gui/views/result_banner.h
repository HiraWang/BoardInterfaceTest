#pragma once

#include <QLabel>
#include <QString>

#include "core/report.h"

namespace bt::gui {

// The large line with the overall result.
class ResultBanner : public QLabel {
    Q_OBJECT

public:
    explicit ResultBanner(QWidget* parent = nullptr);

    // Marks everything shown from now on as coming from the simulated main board.
    void SetSimulated(bool simulated);
    void ShowReady();
    void ShowRunning(int done, int total);
    void ShowResult(const ReportTable& table);

private:
    void Show(const QString& text, const char* fill, const char* color);
    QString Prefix() const;

    bool simulated_ = false;
};

}  // namespace bt::gui
