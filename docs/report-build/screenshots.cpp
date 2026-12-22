// 报告截图工具：离屏渲染登录框、管理员窗口六个标签页、读者窗口三个标签页。
// 所有数据为演示用的合成数据，写入内存数据库，不触碰 data/ 下的库文件。
#include "LoginDialog.h"
#include "MainWindow.h"
#include "library/Database.h"
#include "library/LibraryService.h"

#include <QApplication>
#include <QDateTime>
#include <QLineEdit>
#include <QSqlQuery>
#include <QTabWidget>
#include <QThread>

using namespace lib;

static void pump()
{
    for (int i = 0; i < 20; ++i) {
        QApplication::processEvents();
        QThread::msleep(10);
    }
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    if (argc < 2) {
        qCritical("用法：report-shots <输出目录>");
        return 1;
    }
    const QString out = QString::fromLocal8Bit(argv[1]);
    QFont font(QStringLiteral("PingFang SC"));
    font.setPointSize(13);
    app.setFont(font);

    Database db(QStringLiteral("report-shots"));
    QString error;
    if (!db.open(QStringLiteral(":memory:"), &error)) {
        qCritical("%s", qPrintable(error));
        return 1;
    }
    LibraryService s(db);

    struct BookSeed { const char *isbn, *title, *author, *pub, *cat; int copies; };
    const BookSeed books[] = {
        {"9787111213826", "编译原理", "Alfred V. Aho", "机械工业出版社", "计算机", 5},
        {"9787111544937", "深入理解计算机系统", "Randal E. Bryant", "机械工业出版社", "计算机", 3},
        {"9787302518129", "数据库系统概论", "王珊", "清华大学出版社", "计算机", 4},
        {"9787115428028", "C++ Primer", "Stanley B. Lippman", "电子工业出版社", "计算机", 1},
        {"9787020002207", "呐喊", "鲁迅", "人民文学出版社", "文学", 2},
        {"9787506365437", "活着", "余华", "作家出版社", "文学", 3},
        {"9787544253994", "百年孤独", "加西亚·马尔克斯", "南海出版公司", "文学", 2},
        {"9787100074568", "中国哲学简史", "冯友兰", "商务印书馆", "哲学", 2},
    };
    for (const BookSeed &x : books) {
        Book b;
        b.isbn = x.isbn; b.title = QString::fromUtf8(x.title); b.author = QString::fromUtf8(x.author);
        b.publisher = QString::fromUtf8(x.pub); b.category = QString::fromUtf8(x.cat); b.totalCopies = x.copies;
        s.addBook(b);
    }
    struct ReaderSeed { const char *no, *name, *type, *dept; bool frozen; };
    const ReaderSeed readers[] = {
        {"S2023001", "张三", "学生", "计算机科学与技术学院", false},
        {"S2023002", "李四", "学生", "软件学院", false},
        {"S2023003", "王五", "学生", "数学学院", false},
        {"T2020001", "王老师", "教师", "计算机科学与技术学院", false},
        {"S2022009", "赵六", "学生", "外国语学院", true},
    };
    for (const ReaderSeed &x : readers) {
        Reader r;
        r.readerNo = x.no; r.name = QString::fromUtf8(x.name); r.type = QString::fromUtf8(x.type);
        r.department = QString::fromUtf8(x.dept);
        r.status = x.frozen ? QStringLiteral("FROZEN") : Reader::statusActive();
        s.addReader(r);
    }

    auto borrow = [&](const char *no, const char *isbn, int days) {
        Reader r; Book b;
        s.findReaderByNo(QString::fromUtf8(no), &r);
        s.findBookByIsbn(QString::fromUtf8(isbn), &b);
        const OperationResult res = s.borrowBook(b.id, r.id, days);
        if (!res.ok)
            qWarning("借阅失败：%s", qPrintable(res.message));
        return res.id;
    };
    borrow("S2023001", "9787111213826", 30);
    const qint64 overdueZhang = borrow("S2023001", "9787302518129", 30);
    const qint64 returned = borrow("S2023001", "9787506365437", 14);
    borrow("S2023002", "9787111213826", 30);
    borrow("S2023002", "9787111544937", 60);
    borrow("S2023003", "9787111213826", 30);
    borrow("S2023003", "9787115428028", 30);   // 《C++ Primer》唯一一册被借走，可借 0
    borrow("S2023003", "9787020002207", 7);
    const qint64 overdueTeacher = borrow("T2020001", "9787302518129", 30);
    s.returnLoan(returned);

    // 把两条记录回拨为逾期
    QSqlQuery q(db.db());
    for (qint64 id : {overdueZhang, overdueTeacher}) {
        q.prepare(QStringLiteral("UPDATE loans SET borrow_at=?, due_at=? WHERE id=?"));
        q.addBindValue(QDateTime::currentDateTime().addDays(-45).toString("yyyy-MM-dd HH:mm:ss"));
        q.addBindValue(QDateTime::currentDateTime().addDays(-15).toString("yyyy-MM-dd HH:mm:ss"));
        q.addBindValue(id);
        q.exec();
    }

    // 预约：两条待确认（含一条已借完的书）+ 一条已取消
    auto reserve = [&](const char *no, const char *isbn) {
        Reader r; Book b;
        s.findReaderByNo(QString::fromUtf8(no), &r);
        s.findBookByIsbn(QString::fromUtf8(isbn), &b);
        const OperationResult res = s.reserveBook(b.id, r.id);
        if (!res.ok)
            qWarning("预约失败：%s", qPrintable(res.message));
        return res.id;
    };
    reserve("S2023001", "9787544253994");                 // 张三预约《百年孤独》
    reserve("S2023002", "9787115428028");                 // 李四预约已借完的《C++ Primer》
    const qint64 cancelled = reserve("S2023003", "9787100074568");
    s.cancelReservation(cancelled);

    auto snap = [&](QWidget &w, const QString &name) { w.grab().save(out + "/" + name + ".png"); };

    {   // 登录框
        LoginDialog dlg(s);
        dlg.show();
        pump();
        for (QLineEdit *e : dlg.findChildren<QLineEdit *>()) {
            if (e->placeholderText().startsWith(QStringLiteral("管理员")))
                e->setText(QStringLiteral("S2023001"));
        }
        snap(dlg, "login");
    }

    if (!s.login(QStringLiteral("admin"), QStringLiteral("admin123")).ok)
        return 2;
    {   // 管理员窗口：六个标签页
        MainWindow w(s, QStringLiteral("data/library.db"));
        w.resize(1100, 680);
        w.show();
        pump();
        auto *tabs = w.findChild<QTabWidget *>();
        const char *names[] = {"tab-books", "tab-readers", "tab-loans", "tab-query", "tab-stats",
                               "admin-reservations"};
        for (int i = 0; i < tabs->count(); ++i) {
            tabs->setCurrentIndex(i);
            pump();
            if (i == 3) {
                for (QLineEdit *e : w.findChildren<QLineEdit *>()) {
                    if (e->placeholderText() == QStringLiteral("输入读者证号")) {
                        e->setText(QStringLiteral("S2023001"));
                        emit e->returnPressed();
                    }
                }
                pump();
            }
            snap(w, names[i]);
        }
    }

    s.logout();
    if (!s.login(QStringLiteral("S2023001"), QStringLiteral("123456")).ok)
        return 3;
    {   // 读者窗口：三个标签页
        MainWindow w(s, QStringLiteral("data/library.db"));
        w.resize(1100, 600);
        w.show();
        pump();
        auto *tabs = w.findChild<QTabWidget *>();
        const char *names[] = {"reader-books", "reader-loans", "reader-reservations"};
        for (int i = 0; i < tabs->count(); ++i) {
            tabs->setCurrentIndex(i);
            pump();
            snap(w, names[i]);
        }
    }
    return 0;
}
