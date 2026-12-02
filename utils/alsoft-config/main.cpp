#include "mainwindow.h"
#include <QApplication>

#include "win_main_utf8.h"

int main(int argc, char *argv[])
{
    const auto a = QApplication(argc, argv);
    auto w = MainWindow{};
    w.show();

    return a.exec();
}
