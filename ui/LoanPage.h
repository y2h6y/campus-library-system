#pragma once

#include "Page.h"
#include "library/Entities.h"

#include <QVector>

class QLineEdit;
class QSpinBox;
class QTableWidget;
class QLabel;

namespace lib { class LibraryService; }

/// 借阅 / 归还页：借阅表单 + 在借清单 + 归还操作
class LoanPage : public Page
{
    Q_OBJECT
public:
    explicit LoanPage(lib::LibraryService &service, QWidget *parent = nullptr);

    void refresh() override;

private slots:
    void onBorrow();
    void onReturn();

private:
    void showResult(const lib::OperationResult &result);

    lib::LibraryService &m_service;
    QLineEdit    *m_readerNo   = nullptr;
    QLineEdit    *m_isbn       = nullptr;
    QSpinBox     *m_days       = nullptr;
    QTableWidget *m_table      = nullptr;
    QLabel       *m_summary    = nullptr;
    QVector<lib::Loan> m_loans;
};
