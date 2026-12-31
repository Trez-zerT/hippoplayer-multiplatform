#pragma once

#include "metadata.h"
#include <QDir>
#include <QRegularExpression>
#include <QUrl>

class ListFormat {
    struct Part {
        QString literal;
        int field;
    };
    QList<Part> parts;
    QString format;

  public:
    static QString standard() { return QStringLiteral("{title} [{artist}]"); }
    static QStringList fields() {
        return {"{title}", "{artist}", "{album}", "{filename}", "{ext}",
                "{folder}", "{track}", "{disc}", "{year}"};
    }
    explicit ListFormat(QString value = {}) {
        format = value.trimmed().left(256);
        if (format.isEmpty())
            format = standard();
        if (format == standard())
            return;
        static const QRegularExpression token(R"(\{[a-zA-Z]+\})");
        auto matches = token.globalMatch(format);
        qsizetype start = 0;
        const auto names = fields();
        while (matches.hasNext()) {
            const auto match = matches.next();
            int field = names.indexOf(match.captured().toLower());
            if (field < 0)
                continue;
            parts.append({format.mid(start, match.capturedStart() - start), field});
            start = match.capturedEnd();
        }
        parts.append({format.mid(start), -1});
    }
    QString pattern() const { return format; }
    QString label(const TrackMeta &m, const QString &path, const QString &filename) const {
        const QString title = m.title.isEmpty() ? filename : m.title;
        if (parts.isEmpty())
            return m.artist.isEmpty() ? title : title + " [" + m.artist + "]";
        QString result, pending;
        bool missing = false;
        // Clean separators in the template only: never rewrite punctuation
        // inside a title, an artist name or a URL.
        static const QRegularExpression emptyGroups(R"(\[\s*\]|\(\s*\))");
        static const QRegularExpression separators(R"(^[\s,;|/•-]+$)");
        static const QRegularExpression duplicates(R"(([,;|/•-])(?:\s*[,;|/•-])+)");
        for (const auto &part : parts) {
            pending += part.literal;
            QString value;
            switch (part.field) {
            case 0: value = title; break;
            case 1: value = m.artist; break;
            case 2: value = m.album; break;
            case 3: value = filename; break;
            case 4:
            case 5: {
                const QFileInfo info(path.contains("://") ? QUrl(path).path() : path);
                value = part.field == 4 ? info.suffix() : info.dir().dirName();
                if (value == ".")
                    value.clear();
                break;
            }
            case 6: value = m.track > 0 ? QString::number(m.track) : QString{}; break;
            case 7: value = m.disc > 0 ? QString::number(m.disc) : QString{}; break;
            case 8: value = m.year > 0 ? QString::number(m.year) : QString{}; break;
            }
            value = value.trimmed();
            if (part.field >= 0 && value.isEmpty()) {
                missing = true;
                continue;
            }
            if (missing) {
                qsizetype size;
                do {
                    size = pending.size();
                    pending.remove(emptyGroups);
                } while (pending.size() < size);
                if ((result.isEmpty() || value.isEmpty()) && separators.match(pending).hasMatch())
                    pending.clear();
                else {
                    pending.replace(duplicates, "\\1");
                    while (pending.contains("  "))
                        pending.replace("  ", " ");
                }
            }
            result += pending;
            result += value;
            pending.clear();
            missing = false;
        }
        result = result.trimmed();
        return result.isEmpty() ? filename : result;
    }
};
