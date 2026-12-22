#pragma once

#include "Page.h"

class QTableWidget;
class QLabel;

/// “我的借阅”页（读者账号）：只展示当前登录读者自己的借阅记录与逾期提醒
class MyLoansPage : public Page
{
    Q_OBJECT
public:
    explicit MyLoansPage(lib::LibraryService &service, QWidget *parent = nullptr);

    void refresh() override;

private:
    lib::LibraryService &m_service;
    QLabel       *m_header = nullptr;
    QTableWidget *m_table  = nullptr;
    QLabel       *m_info   = nullptr;
};
