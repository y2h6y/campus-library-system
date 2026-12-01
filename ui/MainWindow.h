#pragma once

#include <QMainWindow>

class QTabWidget;

namespace lib { class LibraryService; }

class BookPage;
class ReaderPage;
class LoanPage;
class QueryPage;
class StatsPage;

/**
 * 主窗口：以标签页组织五个功能模块。
 * 界面层只调用 LibraryService，不直接执行 SQL、不直接改写库存。
 */
class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(lib::LibraryService &service, const QString &dbPath,
                        QWidget *parent = nullptr);

private slots:
    void onTabChanged(int index);
    void onAbout();

private:
    lib::LibraryService &m_service;
    QTabWidget *m_tabs      = nullptr;
    BookPage   *m_bookPage  = nullptr;
    ReaderPage *m_readerPage= nullptr;
    LoanPage   *m_loanPage  = nullptr;
    QueryPage  *m_queryPage = nullptr;
    StatsPage  *m_statsPage = nullptr;
};
