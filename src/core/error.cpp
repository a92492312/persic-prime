#include "error.h"

PersicError::PersicError(Kind kind, const QString& msg)
    : m_kind(kind), m_message(msg)
{
}

QString PersicError::formatted() const {
    switch (m_kind) {
    case Kind::Browser:     return "[BROWSER] " + m_message;
    case Kind::Dom:         return "[DOM] " + m_message;
    case Kind::NoSession:   return "[SESSION] " + m_message;
    case Kind::Timeout:     return "[TIMEOUT] " + m_message;
    case Kind::Io:          return "[IO] " + m_message;
    case Kind::Config:      return "[CONFIG] " + m_message;
    case Kind::Inference:   return "[ИНФЕР] " + m_message;
    case Kind::Tool:        return "[TOOL] " + m_message;
    case Kind::General:     return "[ОШИБКА] " + m_message;
    }
    return m_message;
}

[[noreturn]] void PersicError::raise(Kind kind, const QString& msg) {
    throw PersicError(kind, msg);
}

[[noreturn]] void PersicError::throwIf(bool cond, Kind kind, const QString& msg) {
    if (cond)
        throw PersicError(kind, msg);
    // This should never be reached if cond is true, but suppress the warning
    // by calling a noreturn function
    std::terminate();
}

void PersicError::throwAsException() const {
    throw *this;
}
