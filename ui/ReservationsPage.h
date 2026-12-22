#pragma once

#include "Page.h"

class QTableWidget;
class QLabel;
class QPushButton;

/// 预约管理页（管理员）：查看全部预约，确认借出或取消
class ReservationsPage : public Page
{
    Q_OBJECT
public:
    explicit ReservationsPage(lib::LibraryService &service, QWidget *parent = nullptr);

    void refresh() override;

private slots:
    void onFulfill();
    void onCancel();

private:
    qint64 selectedReservationId() const;

    lib::LibraryService &m_service;
    QTableWidget *m_table   = nullptr;
    QLabel       *m_info    = nullptr;
    QPushButton  *m_fulfill = nullptr;
    QPushButton  *m_cancel  = nullptr;
};
