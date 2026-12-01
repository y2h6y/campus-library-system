#pragma once

#include "Page.h"

class QTableWidget;
class QLabel;

namespace lib { class LibraryService; }

/// 基础统计页：馆藏概况、分类分布、热门图书、逾期清单
class StatsPage : public Page
{
    Q_OBJECT
public:
    explicit StatsPage(lib::LibraryService &service, QWidget *parent = nullptr);

    void refresh() override;

private slots:
    void onRefresh();

private:
    lib::LibraryService &m_service;
    QLabel       *m_overview  = nullptr;
    QTableWidget *m_category  = nullptr;
    QTableWidget *m_topBooks  = nullptr;
    QTableWidget *m_overdue   = nullptr;
};
