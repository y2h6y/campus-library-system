#pragma once

#include "Page.h"
#include "library/Entities.h"

#include <QVector>

class QLineEdit;
class QTableWidget;
class QLabel;

namespace lib { class LibraryService; }

/// 读者管理页：检索、登记、修改、删除
class ReaderPage : public Page
{
    Q_OBJECT
public:
    explicit ReaderPage(lib::LibraryService &service, QWidget *parent = nullptr);

    void refresh() override;

private slots:
    void onSearch();
    void onAdd();
    void onEdit();
    void onDelete();
    void onResetPassword();

private:
    qint64 selectedReaderId() const;
    lib::Reader currentSelection() const;
    void showResult(const lib::OperationResult &result);

    lib::LibraryService &m_service;
    QLineEdit    *m_keyword = nullptr;
    QTableWidget *m_table   = nullptr;
    QLabel       *m_summary = nullptr;
    QVector<lib::Reader> m_readers;
};
