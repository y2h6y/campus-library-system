#pragma once

#include "Page.h"
#include "library/Entities.h"

#include <QVector>

class QLineEdit;
class QTableWidget;
class QLabel;
class QCheckBox;

namespace lib { class LibraryService; }

/// 图书管理页：检索、新增、修改、删除
class BookPage : public Page
{
    Q_OBJECT
public:
    explicit BookPage(lib::LibraryService &service, QWidget *parent = nullptr);

    void refresh() override;

private slots:
    void onSearch();
    void onAdd();
    void onEdit();
    void onDelete();

private:
    qint64 selectedBookId() const;
    lib::Book currentSelection() const;
    void showResult(const lib::OperationResult &result);

    lib::LibraryService &m_service;
    QLineEdit  *m_keyword        = nullptr;
    QCheckBox  *m_onlyAvailable  = nullptr;
    QTableWidget *m_table        = nullptr;
    QLabel     *m_summary        = nullptr;
    QVector<lib::Book> m_books;
};
