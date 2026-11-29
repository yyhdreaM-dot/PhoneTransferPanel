#pragma once

#include <QByteArray>
#include <functional>

class QString;

// Incremental multipart/form-data parser. It never holds a whole upload in
// memory: file bytes are streamed to the callbacks as chunks arrive.
class MultipartParser
{
public:
    using BeginPart = std::function<bool(const QByteArray &headers, QString *error)>;
    using WritePart = std::function<bool(const QByteArray &data, QString *error)>;
    using EndPart = std::function<bool(QString *error)>;

    MultipartParser(QByteArray boundary,
                    BeginPart beginPart,
                    WritePart writePart,
                    EndPart endPart);

    bool feed(const QByteArray &data, QString *error);
    bool finish(QString *error);
    bool isDone() const { return m_state == State::Done; }

private:
    enum class State {
        Start,
        Headers,
        Body,
        Done
    };

    bool process(QString *error);
    static bool fail(QString *error, const QString &message);

    QByteArray m_boundary;
    QByteArray m_prefix;
    QByteArray m_delimiter;
    QByteArray m_buffer;
    State m_state = State::Start;
    BeginPart m_beginPart;
    WritePart m_writePart;
    EndPart m_endPart;
};
