#include "multipartparser.h"

#include <QString>

#include <utility>

namespace {
constexpr qsizetype kMaxPartHeaderBytes = 16 * 1024;
}

MultipartParser::MultipartParser(QByteArray boundary,
                                 BeginPart beginPart,
                                 WritePart writePart,
                                 EndPart endPart)
    : m_boundary(std::move(boundary))
    , m_prefix("--" + m_boundary)
    , m_delimiter("\r\n--" + m_boundary)
    , m_beginPart(std::move(beginPart))
    , m_writePart(std::move(writePart))
    , m_endPart(std::move(endPart))
{
}

bool MultipartParser::fail(QString *error, const QString &message)
{
    if (error)
        *error = message;
    return false;
}

bool MultipartParser::feed(const QByteArray &data, QString *error)
{
    if (m_state == State::Done)
        return true;

    m_buffer.append(data);
    return process(error);
}

bool MultipartParser::finish(QString *error)
{
    if (m_state == State::Done)
        return true;
    return fail(error, QStringLiteral("multipart 上传数据不完整"));
}

bool MultipartParser::process(QString *error)
{
    // A loop is needed because one network chunk can contain the end of one
    // part, the next part's headers, and some of its data.
    while (true) {
        switch (m_state) {
        case State::Start: {
            if (m_buffer.size() < m_prefix.size() + 2)
                return true;

            if (!m_buffer.startsWith(m_prefix))
                return fail(error, QStringLiteral("multipart 边界无效"));

            if (m_buffer.mid(m_prefix.size(), 2) == "--") {
                m_buffer.remove(0, m_prefix.size() + 2);
                if (m_buffer.startsWith("\r\n"))
                    m_buffer.remove(0, 2);
                m_state = State::Done;
                return true;
            }

            if (m_buffer.mid(m_prefix.size(), 2) != "\r\n")
                return fail(error, QStringLiteral("multipart 起始边界格式无效"));

            m_buffer.remove(0, m_prefix.size() + 2);
            m_state = State::Headers;
            break;
        }

        case State::Headers: {
            const qsizetype end = m_buffer.indexOf("\r\n\r\n");
            if (end < 0) {
                if (m_buffer.size() > kMaxPartHeaderBytes)
                    return fail(error, QStringLiteral("上传分片头过大"));
                return true;
            }
            if (end > kMaxPartHeaderBytes)
                return fail(error, QStringLiteral("上传分片头过大"));

            const QByteArray headers = m_buffer.left(end);
            m_buffer.remove(0, end + 4);
            m_state = State::Body;

            if (!m_beginPart(headers, error))
                return false;
            break;
        }

        case State::Body: {
            if (m_buffer.isEmpty())
                return true;

            const qsizetype boundaryAt = m_buffer.indexOf(m_delimiter);

            if (boundaryAt >= 0) {
                const qsizetype suffixAt = boundaryAt + m_delimiter.size();

                // The two bytes after the boundary decide whether this is an
                // intermediate or the final boundary. Wait until both exist.
                if (m_buffer.size() < suffixAt + 2)
                    return true;

                const QByteArray suffix = m_buffer.mid(suffixAt, 2);
                if (suffix == "\r\n" || suffix == "--") {
                    if (boundaryAt > 0) {
                        const QByteArray data = m_buffer.left(boundaryAt);
                        if (!m_writePart(data, error))
                            return false;
                    }

                    m_buffer.remove(0, suffixAt + 2);

                    if (!m_endPart(error))
                        return false;

                    if (suffix == "--") {
                        m_state = State::Done;
                        return true;
                    }

                    m_state = State::Headers;
                    break;
                }

                // A boundary-shaped sequence that isn't followed by CRLF or
                // "--" is ordinary file content. Flush through its CRLF and
                // continue looking for a real boundary.
                const QByteArray data = m_buffer.left(boundaryAt + 2);
                if (!m_writePart(data, error))
                    return false;
                m_buffer.remove(0, boundaryAt + 2);
                break;
            }

            // No boundary yet. Keep enough of the tail to recognize a
            // delimiter that is split across network chunks.
            const qsizetype keep = m_delimiter.size() + 3;
            if (m_buffer.size() > keep) {
                const qsizetype writable = m_buffer.size() - keep;
                if (!m_writePart(m_buffer.left(writable), error))
                    return false;
                m_buffer.remove(0, writable);
            }
            return true;
        }

        case State::Done:
            return true;
        }
    }
}
