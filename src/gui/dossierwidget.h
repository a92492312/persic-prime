#pragma once

#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QTextEdit>
#include <QLineEdit>
#include <QPushButton>
#include <QLabel>
#include <QScrollArea>
#include <functional>

class Soul;
class Memory;

class DossierWidget : public QWidget {
public:
    using SaveCallback = std::function<void(const QString&)>;

    explicit DossierWidget(Soul& soul, Memory* memory = nullptr);

    void setSaveCallback(SaveCallback cb) { m_saveCb = std::move(cb); }
    void refreshCards();
    void reloadPersonaFromDisk();

private:
    void setupUI();
    void loadPersona();
    void savePersona();
    void onAddCard();

    Soul& m_soul;
    Memory* m_memory = nullptr;
    QVBoxLayout* m_layout;
    QScrollArea* m_cardsScroll;
    QVBoxLayout* m_cardsLayout;
    QLineEdit* m_nameInput;
    QLineEdit* m_roleInput;
    QLineEdit* m_noteInput;
    QTextEdit* m_editor;
    QPushButton* m_saveButton;
    QLabel* m_statusLabel;
    QString m_originalText;
    bool m_dirty = false;

    SaveCallback m_saveCb;
};
