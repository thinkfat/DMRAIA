#include "window.hpp"
#include "version.hpp"

#include <QLibraryInfo>
#include <QTranslator>

int main(int argc, char** argv)
{
#ifdef Q_OS_MACOS
    QSurfaceFormat::setDefaultFormat(Waterfall3D::surface_format());
#endif
    QApplication app(argc, argv);
    app.setApplicationVersion(QString::fromLatin1(dmr::software_version));
    const auto locale = QLocale::system();
    QTranslator qt;
    QTranslator analyzer;
    if (analyzer.load(locale, "dmr_analyzer", "_", ":/i18n")) {
        if (qt.load(locale,
                    "qtbase",
                    "_",
                    QLibraryInfo::path(QLibraryInfo::TranslationsPath))) {
            app.installTranslator(&qt);
        }
        app.installTranslator(&analyzer);
    }
    Window window(app.arguments().value(1));
    window.show();
    return app.exec();
}
