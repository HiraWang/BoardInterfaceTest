// boardtest_gui - Qt front end of the QC test. All tests, limits and reports come from bt_core, like in boardtest.
//
// Options: --config FILE   test config (default config/test_config_3boards.json beside the executable)

#include <QApplication>
#include <QDir>
#include <QFont>
#include <QPalette>
#include <QStringList>

#include "gui/main_window.h"
#include "gui/widgets/color.h"

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    // The same look on every PC, also when Windows is in dark mode.
    QApplication::setStyle("Fusion");
    const QColor background(bt::gui::kColorGrayLight);
    QPalette palette(background);
    palette.setColor(QPalette::Highlight, QColor(bt::gui::kColorSelection));
    QApplication::setPalette(palette);
    QFont font = app.font();
    font.setFamilies({"Segoe UI", "Microsoft JhengHei"});
    font.setPointSize(10);
    QApplication::setFont(font);

    const QStringList args = QApplication::arguments();
    QString configPath = QDir(QApplication::applicationDirPath()).filePath("config/test_config_3boards.json");
    const qsizetype configArg = args.indexOf("--config");
    if (configArg >= 0 && configArg + 1 < args.size()) configPath = args[configArg + 1];

    bt::gui::MainWindow window(configPath);
    window.show();
    return QApplication::exec();
}
