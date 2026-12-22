/**
 * 界面冒烟测试
 *
 * 在离屏模式（QT_QPA_PLATFORM=offscreen）下构建主窗口，验证：
 *   - 五个功能页都能正常实例化
 *   - 借阅等业务流程在界面层可正常触发
 *   - 窗口可以完成一次完整绘制，并保存为 ui-screenshot.png 作为界面证据
 */
#include "MainWindow.h"
#include "library/Database.h"
#include "library/LibraryService.h"

#include <QApplication>
#include <QDir>
#include <QPushButton>
#include <QTabWidget>
#include <QtTest>

using namespace lib;

class UiTest : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void mainWindowHasAllPages();
    void windowRenders();
    void readerWindowHasLimitedPages();
    void logoutButtonReturnsToLogin();

private:
    void seed();

    std::unique_ptr<Database> m_db;
    std::unique_ptr<LibraryService> m_service;
};

void UiTest::init()
{
    m_db = std::make_unique<Database>(QStringLiteral("ui-test"));
    QString error;
    QVERIFY2(m_db->open(QStringLiteral(":memory:"), &error), qPrintable(error));
    m_service = std::make_unique<LibraryService>(*m_db);
    seed();
}

void UiTest::cleanup()
{
    m_service.reset();
    m_db.reset();
}

void UiTest::seed()
{
    const QStringList titles = {QStringLiteral("编译原理"), QStringLiteral("数据库系统概论"),
                                QStringLiteral("深入理解计算机系统"), QStringLiteral("呐喊"),
                                QStringLiteral("活着")};
    const QStringList cats = {QStringLiteral("计算机"), QStringLiteral("计算机"),
                              QStringLiteral("计算机"), QStringLiteral("文学"),
                              QStringLiteral("文学")};
    for (int i = 0; i < titles.size(); ++i) {
        Book b;
        b.isbn = QStringLiteral("97800000000%1").arg(10 + i);
        b.title = titles.at(i);
        b.category = cats.at(i);
        b.totalCopies = 3;
        QVERIFY(m_service->addBook(b).ok);
    }

    Reader r;
    r.readerNo = QStringLiteral("S2023001");
    r.name = QStringLiteral("张三");
    r.type = QStringLiteral("学生");
    r.department = QStringLiteral("计算机科学与技术学院");
    QVERIFY(m_service->addReader(r).ok);

    Reader r2;
    r2.readerNo = QStringLiteral("S2023002");
    r2.name = QStringLiteral("李四");
    r2.type = QStringLiteral("学生");
    QVERIFY(m_service->addReader(r2).ok);

    // 制造一条借阅记录，使界面各页都有数据可显示
    Book first;
    QVERIFY(m_service->findBookByIsbn(QStringLiteral("9780000000010"), &first));
    Reader borrower;
    QVERIFY(m_service->findReaderByNo(QStringLiteral("S2023001"), &borrower));
    QVERIFY(m_service->borrowBook(first.id, borrower.id, 30).ok);
}

void UiTest::mainWindowHasAllPages()
{
    MainWindow window(*m_service, QStringLiteral(":memory:"));
    auto *tabs = window.findChild<QTabWidget *>();
    QVERIFY(tabs != nullptr);
    QCOMPARE(tabs->count(), 6);
    QCOMPARE(tabs->tabText(0), QStringLiteral("图书管理"));
    QCOMPARE(tabs->tabText(1), QStringLiteral("读者管理"));
    QCOMPARE(tabs->tabText(2), QStringLiteral("借阅归还"));
    QCOMPARE(tabs->tabText(3), QStringLiteral("条件查询"));
    QCOMPARE(tabs->tabText(4), QStringLiteral("统计"));
    QCOMPARE(tabs->tabText(5), QStringLiteral("预约管理"));
}

void UiTest::readerWindowHasLimitedPages()
{
    QVERIFY(m_service->login(QStringLiteral("S2023001"), QStringLiteral("123456")).ok);
    MainWindow window(*m_service, QStringLiteral(":memory:"));
    auto *tabs = window.findChild<QTabWidget *>();
    QVERIFY(tabs != nullptr);
    QCOMPARE(tabs->count(), 3);
    QCOMPARE(tabs->tabText(0), QStringLiteral("图书查询"));
    QCOMPARE(tabs->tabText(1), QStringLiteral("我的借阅"));
    QCOMPARE(tabs->tabText(2), QStringLiteral("我的预约"));
    // 读者可以借阅和预约，但不应出现图书/读者的增删改按钮
    bool hasBorrow = false, hasReserve = false;
    for (auto *b : window.findChildren<QPushButton *>()) {
        if (!b->isVisibleTo(&window))
            continue;
        if (b->text() == QStringLiteral("借阅"))   hasBorrow = true;
        if (b->text() == QStringLiteral("预约"))   hasReserve = true;
        QVERIFY2(b->text() != QStringLiteral("新增") && b->text() != QStringLiteral("修改")
                     && b->text() != QStringLiteral("删除") && b->text() != QStringLiteral("登记"),
                 qPrintable(QStringLiteral("读者窗口出现写操作按钮：%1").arg(b->text())));
    }
    QVERIFY2(hasBorrow && hasReserve, "读者窗口缺少“借阅”或“预约”按钮");
    // 读者窗口的图书页不应出现写操作按钮
    for (auto *b : window.findChildren<QPushButton *>()) {
        const QString t = b->text();
        QVERIFY2(t != QStringLiteral("新增") && t != QStringLiteral("修改") && t != QStringLiteral("删除")
                     || !b->isVisibleTo(&window),
                 qPrintable(QStringLiteral("读者窗口出现写操作按钮：%1").arg(t)));
    }
}

void UiTest::logoutButtonReturnsToLogin()
{
    QVERIFY(m_service->login(QStringLiteral("admin"), QStringLiteral("admin123")).ok);
    MainWindow window(*m_service, QStringLiteral(":memory:"));
    window.show();
    QTest::qWait(100);

    QPushButton *logoutBtn = nullptr;
    for (auto *b : window.findChildren<QPushButton *>()) {
        if (b->text() == QStringLiteral("退出登录"))
            logoutBtn = b;
    }
    QVERIFY2(logoutBtn != nullptr, "窗口内没有“退出登录”按钮");
    QVERIFY(!window.loggedOut());

    logoutBtn->click();
    QVERIFY(window.loggedOut());          // main() 据此回到登录框
    QVERIFY(!window.isVisible());
}

void UiTest::windowRenders()
{
    MainWindow window(*m_service, QStringLiteral(":memory:"));
    window.resize(1100, 720);
    window.show();
    QTest::qWait(200); // 等待布局与首帧绘制完成

    const QPixmap shot = window.grab();
    QVERIFY2(!shot.isNull(), "窗口未能绘制");
    QVERIFY(shot.width() > 800 && shot.height() > 500);

    const QString path = QDir::current().filePath(QStringLiteral("ui-screenshot.png"));
    QVERIFY2(shot.save(path), qPrintable(QStringLiteral("无法保存界面截图到 %1").arg(path)));
    qInfo("界面截图已保存：%s", qPrintable(path));
}

QTEST_MAIN(UiTest)
#include "test_ui.moc"
