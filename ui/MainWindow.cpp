#include "MainWindow.h"

#include "BookPage.h"
#include "LoanPage.h"
#include "QueryPage.h"
#include "ReaderPage.h"
#include "StatsPage.h"
#include "library/LibraryService.h"

#include <QAction>
#include <QApplication>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QStatusBar>
#include <QTabWidget>

MainWindow::MainWindow(lib::LibraryService &service, const QString &dbPath, QWidget *parent)
    : QMainWindow(parent)
    , m_service(service)
{
    setWindowTitle(QStringLiteral("校园图书借阅管理系统"));
    resize(1100, 720);

    m_tabs = new QTabWidget(this);
    m_bookPage   = new BookPage(service, this);
    m_readerPage = new ReaderPage(service, this);
    m_loanPage   = new LoanPage(service, this);
    m_queryPage  = new QueryPage(service, this);
    m_statsPage  = new StatsPage(service, this);

    m_tabs->addTab(m_bookPage,   QStringLiteral("图书管理"));
    m_tabs->addTab(m_readerPage, QStringLiteral("读者管理"));
    m_tabs->addTab(m_loanPage,   QStringLiteral("借阅归还"));
    m_tabs->addTab(m_queryPage,  QStringLiteral("条件查询"));
    m_tabs->addTab(m_statsPage,  QStringLiteral("统计"));

    setCentralWidget(m_tabs);

    // 菜单
    auto *fileMenu = menuBar()->addMenu(QStringLiteral("文件"));
    auto *quit = fileMenu->addAction(QStringLiteral("退出"));
    quit->setShortcut(QKeySequence::Quit);
    connect(quit, &QAction::triggered, this, &QWidget::close);

    auto *helpMenu = menuBar()->addMenu(QStringLiteral("帮助"));
    auto *about = helpMenu->addAction(QStringLiteral("关于"));
    connect(about, &QAction::triggered, this, &MainWindow::onAbout);

    // 状态栏
    statusBar()->addWidget(new QLabel(QStringLiteral("数据库：%1").arg(dbPath), this));
    statusBar()->addPermanentWidget(new QLabel(QStringLiteral("C++17 / Qt Widgets / SQLite"), this));

    connect(m_tabs, &QTabWidget::currentChanged, this, &MainWindow::onTabChanged);

    onTabChanged(0);
}

void MainWindow::onTabChanged(int index)
{
    Page *page = qobject_cast<Page *>(m_tabs->widget(index));
    if (page)
        page->refresh();

    // 借阅/归还页与统计页在数据变化后需要与其他页保持同步
    if (index == 2 && m_statsPage)
        m_statsPage->refresh();
}

void MainWindow::onAbout()
{
    QMessageBox::about(
        this, QStringLiteral("关于"),
        QStringLiteral("<h3>校园图书借阅管理系统</h3>"
                       "<p>高阶综合性实践（软件）验证原型</p>"
                       "<p>分层结构：界面层（Qt Widgets）— 业务逻辑层 — 数据访问层（SQLite）</p>"
                       "<p>技术栈：C++17 / Qt 6 / SQLite</p>"));
}
