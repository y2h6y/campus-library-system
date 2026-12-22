#include "LoginDialog.h"
#include "MainWindow.h"
#include "library/Database.h"
#include "library/LibraryService.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QDateTime>
#include <QDir>
#include <QMessageBox>

namespace {

/// 首次运行时写入少量演示数据，便于直接体验界面
void seedDemoData(lib::LibraryService &service)
{
    if (service.searchBooks(lib::BookFilter{}).size() > 0)
        return;

    struct SeedBook { const char *isbn; const char *title; const char *author;
                      const char *publisher; const char *category; int copies; };
    const SeedBook seeds[] = {
        {"9787111213826", "编译原理", "Alfred V. Aho", "机械工业出版社", "计算机", 5},
        {"9787111544937", "深入理解计算机系统", "Randal E. Bryant", "机械工业出版社", "计算机", 3},
        {"9787302518129", "数据库系统概论", "王珊", "清华大学出版社", "计算机", 4},
        {"9787020002207", "呐喊", "鲁迅", "人民文学出版社", "文学", 2},
        {"9787506365437", "活着", "余华", "作家出版社", "文学", 3},
    };
    for (const SeedBook &s : seeds) {
        lib::Book b;
        b.isbn        = QString::fromUtf8(s.isbn);
        b.title       = QString::fromUtf8(s.title);
        b.author      = QString::fromUtf8(s.author);
        b.publisher   = QString::fromUtf8(s.publisher);
        b.category    = QString::fromUtf8(s.category);
        b.totalCopies = s.copies;
        service.addBook(b);
    }

    struct SeedReader { const char *no; const char *name; const char *type; const char *dept; };
    const SeedReader readers[] = {
        {"S2023001", "张三", "学生", "计算机科学与技术学院"},
        {"S2023002", "李四", "学生", "软件学院"},
        {"T2020001", "王老师", "教师", "计算机科学与技术学院"},
    };
    for (const SeedReader &s : readers) {
        lib::Reader r;
        r.readerNo   = QString::fromUtf8(s.no);
        r.name       = QString::fromUtf8(s.name);
        r.type       = QString::fromUtf8(s.type);
        r.department = QString::fromUtf8(s.dept);
        r.status     = lib::Reader::statusActive();
        service.addReader(r);
    }
}

} // namespace

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("校园图书借阅管理系统"));
    QApplication::setApplicationVersion(QStringLiteral("1.0.0"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("校园图书借阅管理系统（验证原型）"));
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption dbOption(
        {QStringLiteral("d"), QStringLiteral("db")},
        QStringLiteral("指定数据库文件路径，默认 ./data/library.db"),
        QStringLiteral("path"));
    const QCommandLineOption demoOption(
        QStringLiteral("demo"),
        QStringLiteral("数据库为空时写入演示数据"));
    parser.addOption(dbOption);
    parser.addOption(demoOption);
    parser.process(app);

    QString dbPath = parser.value(dbOption);
    if (dbPath.isEmpty())
        dbPath = QDir::current().filePath(QStringLiteral("data/library.db"));

    // 确保目录存在
    QDir().mkpath(QFileInfo(dbPath).absolutePath());

    lib::Database db;
    QString error;
    if (!db.open(dbPath, &error)) {
        QMessageBox::critical(nullptr, QStringLiteral("数据库错误"), error);
        return 1;
    }

    lib::LibraryService service(db);
    if (parser.isSet(demoOption))
        seedDemoData(service); // 演示数据在登录之前以内部身份写入

    // 登录 → 主窗口；“退出登录”后回到登录框，关闭登录框则退出程序
    while (true) {
        service.logout();
        LoginDialog login(service);
        if (login.exec() != QDialog::Accepted)
            return 0;

        MainWindow window(service, dbPath);
        window.setAttribute(Qt::WA_DeleteOnClose, false);
        window.show();
        app.exec();
        if (!window.loggedOut())
            return 0;
    }
}
