// Hộp thoại cho công cụ luận văn: cước chú, chú thích hình/bảng, mục lục, số trang.
#include "i18n.h"
#include "mainwindow.h"
#include <QtWidgets>

static QDialogButtonBox *okCancel(QDialog &d) {
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Ok)->setText(L("Đồng ý"));
    bb->button(QDialogButtonBox::Cancel)->setText(L("Huỷ"));
    QObject::connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    QObject::connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    return bb;
}

// id < 0: chèn chú thích mới tại con trỏ; ngược lại sửa chú thích đó
void MainWindow::footnoteDialog(int id, bool endnote) {
    if (id >= Doc::END_NOTE) endnote = true;
    QDialog d(this);
    d.setWindowTitle(endnote ? (id < 0 ? L("Chèn chú thích cuối văn bản") : L("Sửa chú thích cuối văn bản"))
                             : (id < 0 ? L("Chèn chú thích cuối trang") : L("Sửa chú thích cuối trang")));
    auto *v = new QVBoxLayout(&d);
    auto *text = new QPlainTextEdit(id < 0 ? QString() : ed->doc.notes.value(id));
    text->setObjectName("footnoteText");
    text->setTabChangesFocus(true);
    v->addWidget(new QLabel(L("Nội dung chú thích:")));
    v->addWidget(text);
    v->addWidget(okCancel(d));
    d.resize(460, 220);
    text->setFocus();
    if (d.exec()) {
        if (id < 0) ed->insertFootnote(text->toPlainText(), endnote);
        else ed->editFootnote(id, text->toPlainText());
    }
    ed->setFocus();
}

void MainWindow::captionDialog() {
    QDialog d(this);
    d.setWindowTitle(L("Chèn chú thích hình, bảng"));
    auto *f = new QFormLayout(&d);
    auto *label = new QComboBox;
    label->setEditable(true);
    label->addItems({"Bảng", "Hình", "Sơ đồ", "Biểu đồ", "Table", "Figure"});
    auto *text = new QLineEdit;
    text->setObjectName("captionText");
    f->addRow(L("Nhãn:"), label);
    f->addRow(L("Tên:"), text);
    f->addRow(new QLabel(L("Số thứ tự được đánh tự động. Tên bảng đặt trên bảng, tên hình đặt dưới hình.")));
    f->addRow(okCancel(d));
    d.setMinimumWidth(460);
    text->setFocus();
    if (d.exec()) ed->insertCaption(label->currentText(), text->text());
    ed->setFocus();
}

void MainWindow::otherListDialog() {
    bool ok = false;
    const QString label = QInputDialog::getItem(this, L("Danh mục theo nhãn"), L("Nhãn:"), {"Sơ đồ", "Biểu đồ", "Table", "Figure"}, 0, true, &ok);
    if (ok && !label.trimmed().isEmpty()) ed->insertToc(label.trimmed());
    ed->setFocus();
}

void MainWindow::pageNumberDialog() {
    QDialog d(this);
    d.setWindowTitle(L("Định dạng số trang"));
    auto *f = new QFormLayout(&d);
    auto *fmt = new QComboBox;
    const QPair<const char *, const char *> kinds[] = {{"1, 2, 3", "decimal"}, {"i, ii, iii", "lowerRoman"}, {"I, II, III", "upperRoman"},
                                                        {"a, b, c", "lowerLetter"}, {"A, B, C", "upperLetter"}};
    for (const auto &k : kinds) fmt->addItem(k.first, QString(k.second));
    auto *restart = new QCheckBox(L("Bắt đầu lại từ số:"));
    auto *start = new QSpinBox;
    start->setRange(1, 9999);
    start->setEnabled(false);
    connect(restart, &QCheckBox::toggled, start, &QWidget::setEnabled);
    f->addRow(L("Kiểu số:"), fmt);
    f->addRow(restart, start);
    f->addRow(new QLabel(L("Áp dụng cho phân đoạn đang đặt con trỏ.")));
    f->addRow(okCancel(d));
    if (d.exec()) ed->setPageNumbering(fmt->currentData().toString(), restart->isChecked() ? start->value() : -1);
    ed->setFocus();
}
