#pragma once

#include <QMainWindow>

class QTabWidget;

namespace lib { class LibraryService; }

class BookPage;
class ReaderPage;
class LoanPage;
class QueryPage;
class StatsPage;
class MyLoansPage;
class ReservationsPage;
class MyReservationsPage;

/**
 * 主窗口：按登录角色组织标签页。
 *  - 管理员：图书管理 / 读者管理 / 借阅归还 / 条件查询 / 统计 / 预约管理 六个模块
 *  - 读者：  图书查询（可借阅、预约）/ 我的借阅 / 我的预约 三个模块
 * 显示哪些标签页只是体验层面的约束，真正的权限校验在 LibraryService 中。
 * 界面层只调用 LibraryService，不直接执行 SQL、不直接改写库存。
 */
class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(lib::LibraryService &service, const QString &dbPath,
                        QWidget *parent = nullptr);

    /// 用户点击“退出登录”后为 true，main() 据此重新弹出登录框
    bool loggedOut() const { return m_loggedOut; }

private slots:
    void onTabChanged(int index);
    void onAbout();
    void onChangePassword();
    void onLogout();

private:
    lib::LibraryService &m_service;
    QTabWidget *m_tabs      = nullptr;
    BookPage   *m_bookPage  = nullptr;
    ReaderPage *m_readerPage= nullptr;
    LoanPage   *m_loanPage  = nullptr;
    QueryPage  *m_queryPage = nullptr;
    StatsPage  *m_statsPage = nullptr;
    MyLoansPage *m_myLoansPage = nullptr;
    ReservationsPage   *m_reservationsPage   = nullptr;
    MyReservationsPage *m_myReservationsPage = nullptr;
    bool        m_loggedOut = false;
};
