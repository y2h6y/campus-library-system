#pragma once

#include "Page.h"

class QLineEdit;
class QCheckBox;
class QTableWidget;
class QLabel;

namespace lib { class LibraryService; }

/// 条件查询页：图书多条件检索 + 读者借阅记录检索
class QueryPage : public Page
{
    Q_OBJECT
public:
    explicit QueryPage(lib::LibraryService &service, QWidget *parent = nullptr);

    void refresh() override;

private slots:
    void onSearchBooks();
    void onSearchReader();

private:
    lib::LibraryService &m_service;

    QLineEdit    *m_title     = nullptr;
    QLineEdit    *m_author    = nullptr;
    QLineEdit    *m_category  = nullptr;
    QLineEdit    *m_isbn      = nullptr;
    QCheckBox    *m_available = nullptr;
    QTableWidget *m_bookTable = nullptr;
    QLabel       *m_bookInfo  = nullptr;

    QLineEdit    *m_readerNo  = nullptr;
    QTableWidget *m_loanTable = nullptr;
    QLabel       *m_loanInfo  = nullptr;
};
