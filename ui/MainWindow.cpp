#include "MainWindow.h"

#include "BookPage.h"
#include "LoanPage.h"
#include "LoginDialog.h"
#include "MyLoansPage.h"
#include "MyReservationsPage.h"
#include "ReservationsPage.h"
#include "QueryPage.h"
#include "ReaderPage.h"
#include "StatsPage.h"
#include "library/LibraryService.h"

#include <QAction>
#include <QApplication>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QStatusBar>
#include <QTabWidget>

MainWindow::MainWindow(lib::LibraryService &service, const QString &dbPath, QWidget *parent)
    : QMainWindow(parent)
    , m_service(service)
{
    setWindowTitle(QStringLiteral("校园图书借阅管理系统"));
    resize(1100, 720);

    const lib::User &user = service.currentUser();
    m_tabs = new QTabWidget(this);
    m_bookPage = new BookPage(service, this);
    if (service.isAdmin()) {
        m_readerPage = new ReaderPage(service, this);
        m_loanPage   = new LoanPage(service, this);
        m_queryPage  = new QueryPage(service, this);
        m_statsPage  = new StatsPage(service, this);
        m_reservationsPage = new ReservationsPage(service, this);

        m_tabs->addTab(m_bookPage,   QStringLiteral("图书管理"));
        m_tabs->addTab(m_readerPage, QStringLiteral("读者管理"));
        m_tabs->addTab(m_loanPage,   QStringLiteral("借阅归还"));
        m_tabs->addTab(m_queryPage,  QStringLiteral("条件查询"));
        m_tabs->addTab(m_statsPage,  QStringLiteral("统计"));
        m_tabs->addTab(m_reservationsPage, QStringLiteral("预约管理"));
    } else {
        // 读者：检索馆藏并为自己借阅/预约，查看自己的借阅与预约
        m_bookPage->setReadOnly(true);
        m_myLoansPage = new MyLoansPage(service, this);
        m_myReservationsPage = new MyReservationsPage(service, this);
        m_tabs->addTab(m_bookPage,    QStringLiteral("图书查询"));
        m_tabs->addTab(m_myLoansPage, QStringLiteral("我的借阅"));
        m_tabs->addTab(m_myReservationsPage, QStringLiteral("我的预约"));
    }

    setCentralWidget(m_tabs);

    // 菜单
    auto *fileMenu = menuBar()->addMenu(QStringLiteral("文件"));
    auto *quit = fileMenu->addAction(QStringLiteral("退出"));
    quit->setShortcut(QKeySequence::Quit);
    connect(quit, &QAction::triggered, this, &QWidget::close);

    auto *accountMenu = menuBar()->addMenu(QStringLiteral("账号"));
    auto *changePw = accountMenu->addAction(QStringLiteral("修改密码…"));
    auto *logout   = accountMenu->addAction(QStringLiteral("退出登录"));
    connect(changePw, &QAction::triggered, this, &MainWindow::onChangePassword);
    connect(logout, &QAction::triggered, this, &MainWindow::onLogout);

    auto *helpMenu = menuBar()->addMenu(QStringLiteral("帮助"));
    auto *about = helpMenu->addAction(QStringLiteral("关于"));
    connect(about, &QAction::triggered, this, &MainWindow::onAbout);

    // 状态栏
    statusBar()->addWidget(new QLabel(QStringLiteral("数据库：%1").arg(dbPath), this));
    statusBar()->addWidget(new QLabel(QStringLiteral("　当前用户：%1（%2）")
                                          .arg(user.isAdmin() ? user.username : user.displayName,
                                               user.isAdmin() ? QStringLiteral("管理员") : QStringLiteral("读者")),
                                      this));
    // 窗口内的可见入口：macOS 上菜单栏在屏幕顶部，窗口里看不到“账号”菜单
    auto *logoutBtn = new QPushButton(QStringLiteral("退出登录"), this);
    logoutBtn->setObjectName(QStringLiteral("logoutButton"));
    logoutBtn->setToolTip(QStringLiteral("返回登录界面，可切换其他账号"));
    connect(logoutBtn, &QPushButton::clicked, this, &MainWindow::onLogout);
    statusBar()->addPermanentWidget(logoutBtn);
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
    if (m_loanPage && m_tabs->widget(index) == m_loanPage && m_statsPage)
        m_statsPage->refresh();
}

void MainWindow::onChangePassword()
{
    changePasswordDialog(this, m_service);
}

void MainWindow::onLogout()
{
    m_loggedOut = true;
    close();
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
