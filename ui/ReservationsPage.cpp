#include "ReservationsPage.h"

#include "library/LibraryService.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

namespace {

QString statusText(const QString &status)
{
    if (status == lib::Reservation::statusActive())    return QStringLiteral("待确认");
    if (status == lib::Reservation::statusFulfilled()) return QStringLiteral("已借出");
    if (status == lib::Reservation::statusCancelled()) return QStringLiteral("已取消");
    return QStringLiteral("已过期");
}

} // namespace

ReservationsPage::ReservationsPage(lib::LibraryService &service, QWidget *parent)
    : Page(parent)
    , m_service(service)
{
    auto *toolbar = new QHBoxLayout;
    auto *refreshBtn = new QPushButton(QStringLiteral("刷新"), this);
    m_fulfill = new QPushButton(QStringLiteral("确认借出"), this);
    m_cancel  = new QPushButton(QStringLiteral("取消预约"), this);
    m_fulfill->setToolTip(QStringLiteral("把所选预约转为正式借阅；库存不足时会失败，预约继续等待"));
    toolbar->addWidget(new QLabel(QStringLiteral("预约不锁库存，确认借出时才扣减库存。"), this));
    toolbar->addStretch(1);
    toolbar->addWidget(refreshBtn);
    toolbar->addWidget(m_fulfill);
    toolbar->addWidget(m_cancel);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(8);
    m_table->setHorizontalHeaderLabels({QStringLiteral("记录号"), QStringLiteral("读者证号"),
                                        QStringLiteral("读者"), QStringLiteral("ISBN"),
                                        QStringLiteral("题名"), QStringLiteral("预约时间"),
                                        QStringLiteral("有效期至"), QStringLiteral("状态")});
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setAlternatingRowColors(true);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);

    m_info = new QLabel(this);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(toolbar);
    layout->addWidget(m_table, 1);
    layout->addWidget(m_info);

    connect(refreshBtn, &QPushButton::clicked, this, &ReservationsPage::refresh);
    connect(m_fulfill, &QPushButton::clicked, this, &ReservationsPage::onFulfill);
    connect(m_cancel, &QPushButton::clicked, this, &ReservationsPage::onCancel);
}

void ReservationsPage::refresh()
{
    const QVector<lib::Reservation> list = m_service.reservations(500);
    int waiting = 0;
    m_table->setRowCount(list.size());
    for (int row = 0; row < list.size(); ++row) {
        const lib::Reservation &v = list.at(row);
        if (v.active())
            ++waiting;
        const QStringList cells = {QString::number(v.id), v.readerNo, v.readerName, v.isbn,
                                   v.bookTitle, v.createdAt, v.expiresAt, statusText(v.status)};
        for (int col = 0; col < cells.size(); ++col)
            m_table->setItem(row, col, new QTableWidgetItem(cells.at(col)));
    }
    m_info->setText(QStringLiteral("共 %1 条预约，其中 %2 条待确认").arg(list.size()).arg(waiting));
}

qint64 ReservationsPage::selectedReservationId() const
{
    const QList<QTableWidgetItem *> items = m_table->selectedItems();
    if (items.isEmpty())
        return 0;
    return m_table->item(items.first()->row(), 0)->text().toLongLong();
}

void ReservationsPage::onFulfill()
{
    const qint64 id = selectedReservationId();
    if (id <= 0) {
        QMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("请先选择一条预约"));
        return;
    }
    const lib::OperationResult r = m_service.fulfillReservation(id);
    if (r.ok)
        QMessageBox::information(this, QStringLiteral("成功"), r.message);
    else
        QMessageBox::warning(this, QStringLiteral("操作失败"), r.message);
    refresh();
}

void ReservationsPage::onCancel()
{
    const qint64 id = selectedReservationId();
    if (id <= 0) {
        QMessageBox::information(this, QStringLiteral("提示"), QStringLiteral("请先选择一条预约"));
        return;
    }
    if (QMessageBox::question(this, QStringLiteral("确认取消"),
                              QStringLiteral("确定要取消所选预约吗？"))
            != QMessageBox::Yes)
        return;
    const lib::OperationResult r = m_service.cancelReservation(id);
    if (r.ok)
        QMessageBox::information(this, QStringLiteral("成功"), r.message);
    else
        QMessageBox::warning(this, QStringLiteral("操作失败"), r.message);
    refresh();
}
