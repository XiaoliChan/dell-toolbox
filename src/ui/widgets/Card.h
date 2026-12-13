#pragma once

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>

namespace dtb::ui {

// Samsung Magician-style card: optional title lives inside the panel's header
// row; content goes into bodyLayout().
class Card : public QFrame {
public:
    explicit Card(const QString& title, QWidget* parent = nullptr) : QFrame(parent) {
        setObjectName(QStringLiteral("card"));
        auto* outer = new QVBoxLayout(this);
        outer->setContentsMargins(18, 14, 18, 18);
        outer->setSpacing(12);

        m_header = new QHBoxLayout;
        m_header->setSpacing(10);
        if (!title.isEmpty()) {
            auto* t = new QLabel(title, this);
            t->setObjectName(QStringLiteral("cardTitle"));
            m_header->addWidget(t);
        }
        m_header->addStretch(1);
        outer->addLayout(m_header);

        m_body = new QVBoxLayout;
        m_body->setContentsMargins(0, 0, 0, 0);
        m_body->setSpacing(10);
        outer->addLayout(m_body);
    }

    QVBoxLayout* bodyLayout() const { return m_body; }
    QHBoxLayout* headerLayout() const { return m_header; }

private:
    QHBoxLayout* m_header = nullptr;
    QVBoxLayout* m_body = nullptr;
};

} // namespace dtb::ui
