#pragma once

#include <QString>
#include <QException>

class PersicError : public QException {
public:
    enum class Kind {
        Browser,
        Dom,
        NoSession,
        Timeout,
        Io,
        Config,
        Inference,
        Tool,
        General
    };

    explicit PersicError(Kind kind = Kind::General, const QString& msg = QString());
    Kind kind() const { return m_kind; }
    QString message() const { return m_message; }
    QString formatted() const;

    [[noreturn]] static void raise(Kind kind, const QString& msg);
    [[noreturn]] static void throwIf(bool cond, Kind kind, const QString& msg);

    void throwAsException() const;

protected:
    Kind m_kind = Kind::General;
    QString m_message;
};
