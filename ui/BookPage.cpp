#include "BookPage.h"

#include "library/LibraryService.h"

#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

namespace {

/// 新增 / 编辑图书对话框
bool editBookDialog(QWidget *parent, lib::Book &book, bool isNew)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(isNew ? QStringLiteral("新增图书") : QStringLiteral("修改图书"));

    auto *isbn      = new QLineEdit(book.isbn, &dlg);
    auto *title     = new QLineEdit(book.title, &dlg);
    auto *author    = new QLineEdit(book.author, &dlg);
    auto *publisher = new QLineEdit(book.publisher, &dlg);
    auto *category  = new QLineEdit(book.category, &dlg);
    auto *total     = new QSpinBox(&dlg);
    total->setRange(0, 100000);
    total->setValue(book.totalCopies > 0 ? book.totalCopies : 1);

    auto *form = new QFormLayout;
    form->addRow(QStringLiteral("ISBN *"), isbn);
    form->addRow(QStringLiteral("题名 *"), title);
    form->addRow(QStringLiteral("作者"), author);
    form->addRow(QStringLiteral("出版社"), publisher);
    form->addRow(QStringLiteral("分类"), category);
    form->addRow(QStringLiteral("总册数"), total);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    auto *layout = new QVBoxLayout(&dlg);
    layout->addLayout(form);
    layout->addWidget(buttons);

    if (dlg.exec() != QDialog::Accepted)
        return false;

    const int delta = total->value() - book.totalCopies;
    book.isbn            = isbn->text().trimmed();
    book.title           = title->text().trimmed();
    book.author          = author->text().trimmed();
    book.publisher       = publisher->text().trimmed();
    book.category        = category->text().trimmed();
    book.totalCopies     = total->value();
    // 编辑时按册数变化同步可借册数；新增时全部可借
    book.availableCopies = isNew ? book.totalCopies
                                 : qBound(0, book.availableCopies + delta, book.totalCopies);
    return true;
}

} // namespace

BookPage::BookPage(lib::LibraryService &service, QWidget *parent)
    : Page(parent)
    , m_service(service)
{
    auto *searchRow = new QHBoxLayout;
    m_keyword = new QLineEdit(this);
    m_keyword->setPlaceholderText(QStringLiteral("题名 / 作者 / ISBN 关键字"));
    m_onlyAvailable = new QCheckBox(QStringLiteral("仅显示可借"), this);

    auto *searchBtn = new QPushButton(QStringLiteral("查询"), this);
    auto *addBtn    = new QPushButton(QStringLiteral("新增"), this);
    auto *editBtn   = new QPushButton(QStringLiteral("修改"), this);
    auto *delBtn    = new QPushButton(QStringLiteral("删除"), this);

    searchRow->addWidget(new QLabel(QStringLiteral("检索："), this));
    searchRow->addWidget(m_keyword, 1);
    searchRow->addWidget(m_onlyAvailable);
    searchRow->addWidget(searchBtn);
    searchRow->addSpacing(12);
    m_borrowBtn  = new QPushButton(QStringLiteral("借阅"), this);
    m_reserveBtn = new QPushButton(QStringLiteral("预约"), this);
    m_borrowBtn->setToolTip(QStringLiteral("借阅所选图书（借期 30 天），库存立即扣减"));
    m_reserveBtn->setToolTip(QStringLiteral("预约所选图书，由管理员确认后借出"));
    m_borrowBtn->setVisible(false);   // 仅读者账号显示
    m_reserveBtn->setVisible(false);

    searchRow->addWidget(addBtn);
    searchRow->addWidget(editBtn);
    searchRow->addWidget(delBtn);
    searchRow->addSpacing(12);
    searchRow->addWidget(m_borrowBtn);
    searchRow->addWidget(m_reserveBtn);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(8);
    m_table->setHorizontalHeaderLabels({QStringLiteral("ID"), QStringLiteral("ISBN"),
                                        QStringLiteral("题名"), QStringLiteral("作者"),
                                        QStringLiteral("出版社"), QStringLiteral("分类"),
                                        QStringLiteral("总册数"), QStringLiteral("可借册数")});
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setAlternatingRowColors(true);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setStretchLastSection(false);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);

    m_summary = new QLabel(this);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(searchRow);
    layout->addWidget(m_table, 1);
    layout->addWidget(m_summary);

    connect(searchBtn, &QPushButton::clicked, this, &BookPage::onSearch);
    connect(m_keyword, &QLineEdit::returnPressed, this, &BookPage::onSearch);
    connect(m_keyword, &QLineEdit::textChanged, this, &BookPage::onSearch);
    connect(m_onlyAvailable, &QCheckBox::toggled, this, &BookPage::onSearch);
    connect(addBtn,  &QPushButton::clicked, this, &BookPage::onAdd);
    connect(editBtn, &QPushButton::clicked, this, &BookPage::onEdit);
    connect(delBtn,  &QPushButton::clicked, this, &BookPage::onDelete);
    connect(m_table, &QTableWidget::doubleClicked, this, &BookPage::onEdit);

    connect(m_borrowBtn,  &QPushButton::clicked, this, &BookPage::onBorrow);
    connect(m_reserveBtn, &QPushButton::clicked, this, &BookPage::onReserve);

    m_writeButtons = {addBtn, editBtn, delBtn};
}

void BookPage::setReadOnly(bool readOnly)
{
    m_readOnly = readOnly;
    for (QPushButton *b : m_writeButtons)
        b->setVisible(!readOnly);
    m_borrowBtn->setVisible(readOnly);
    m_reserveBtn->setVisible(readOnly);
}

void BookPage::onBorrow()
{
    const lib::Book book = currentSelection();
    if (book.id <= 0) {
        QMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("请先选择一本图书"));
        return;
    }
    showResult(m_service.borrowBook(book.id, m_service.currentUser().readerId, 30));
    refresh();
}

void BookPage::onReserve()
{
    const lib::Book book = currentSelection();
    if (book.id <= 0) {
        QMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("请先选择一本图书"));
        return;
    }
    showResult(m_service.reserveBook(book.id, m_service.currentUser().readerId));
    refresh();
}

void BookPage::refresh()
{
    onSearch();
}

void BookPage::onSearch()
{
    lib::BookFilter filter;
    filter.keyword       = m_keyword->text();
    filter.onlyAvailable = m_onlyAvailable->isChecked();
    filter.limit         = 500;

    qint64 total = 0;
    m_books = m_service.searchBooks(filter, &total);

    m_table->setRowCount(m_books.size());
    for (int row = 0; row < m_books.size(); ++row) {
        const lib::Book &b = m_books.at(row);
        const QStringList cells = {
            QString::number(b.id), b.isbn, b.title, b.author,
            b.publisher, b.category,
            QString::number(b.totalCopies), QString::number(b.availableCopies)};
        for (int col = 0; col < cells.size(); ++col)
            m_table->setItem(row, col, new QTableWidgetItem(cells.at(col)));
    }
    m_summary->setText(QStringLiteral("共 %1 条记录（当前显示 %2 条）").arg(total).arg(m_books.size()));
}

qint64 BookPage::selectedBookId() const
{
    const QList<QTableWidgetItem *> items = m_table->selectedItems();
    if (items.isEmpty())
        return 0;
    const int row = items.first()->row();
    return m_table->item(row, 0)->text().toLongLong();
}

lib::Book BookPage::currentSelection() const
{
    const qint64 id = selectedBookId();
    for (const lib::Book &b : m_books) {
        if (b.id == id)
            return b;
    }
    return {};
}

void BookPage::onAdd()
{
    if (m_readOnly)
        return;
    lib::Book book;
    if (!editBookDialog(this, book, true))
        return;
    showResult(m_service.addBook(book));
    refresh();
}

void BookPage::onEdit()
{
    if (m_readOnly)
        return;
    lib::Book book = currentSelection();
    if (book.id <= 0) {
        QMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("请先在表格中选择一本图书"));
        return;
    }
    if (!editBookDialog(this, book, false))
        return;
    showResult(m_service.updateBook(book));
    refresh();
}

void BookPage::onDelete()
{
    if (m_readOnly)
        return;
    const qint64 id = selectedBookId();
    if (id <= 0) {
        QMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("请先在表格中选择一本图书"));
        return;
    }
    if (QMessageBox::question(this, QStringLiteral("确认删除"),
                              QStringLiteral("确定要删除所选的图书吗？"))
            != QMessageBox::Yes)
        return;
    showResult(m_service.removeBook(id));
    refresh();
}

void BookPage::showResult(const lib::OperationResult &result)
{
    if (result.ok)
        QMessageBox::information(this, QStringLiteral("成功"), result.message);
    else
        QMessageBox::warning(this, QStringLiteral("操作失败"), result.message);
}
