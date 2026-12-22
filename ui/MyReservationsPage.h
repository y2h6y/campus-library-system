#pragma once

#include "Page.h"

class QTableWidget;
class QLabel;
class QPushButton;

/// “我的预约”页（读者账号）：查看并取消本人提交的预约
class MyReservationsPage : public Page
{
    Q_OBJECT
public:
    explicit MyReservationsPage(lib::LibraryService &service, QWidget *parent = nullptr);

    void refresh() override;

private slots:
    void onCancel();

private:
    qint64 selectedReservationId() const;

    lib::LibraryService &m_service;
    QTableWidget *m_table  = nullptr;
    QLabel       *m_info   = nullptr;
    QPushButton  *m_cancel = nullptr;
};
