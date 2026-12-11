// *****************************************************************************
// * This file is part of wxqt.  Licensed under the GNU General Public License v3.
// * See the COPYING file for the full license text.
// *****************************************************************************

#include "gfs/TarReader.h"
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QTextStream>
#include <algorithm>
#include <chrono>
#include "objects/URL.h"
#include "util/UtilityGzip.h"

namespace {
    // a member found missing (the tar not posted, or without that hour yet): the answer kept a few minutes, so a chart drawn again, or its next hour, does not ask the server each time
    std::mutex missingMutex;
    std::map<std::string, std::pair<std::chrono::steady_clock::time_point, std::string>> missing;
    constexpr auto missingFor = std::chrono::minutes(3);
    // the most a file of a tar may be (an hour of a model is some hundreds of megabytes at the most): a header that says more is not believed
    const long long maxMember = 1536ll * 1024 * 1024;

    struct Member {
        long long offset{0};   // of the file's bytes in the tar
        long long size{0};
    };

    // one download or unpacking of a file at a time: the charts of a screen ask for many fields of the same hour at once
    std::mutex& lockFor(const QString& key) {
        static std::mutex guard;
        static std::map<QString, std::unique_ptr<std::mutex>> locks;
        const std::lock_guard lock{guard};
        auto& slot = locks[key];
        if (!slot) {
            slot = std::make_unique<std::mutex>();
        }
        return *slot;
    }

    // The tar's entries ("name offset size next" a line) up to and including the one wanted: the headers are walked by range, a file at a time, and what was seen is kept for the next hour.
    bool findMember(const std::string& url, const QString& indexPath, const std::string& name, Member& out, std::string& error) {
        std::map<std::string, Member> seen;
        long long next = 0;
        QFile file{indexPath};
        if (file.open(QIODevice::ReadOnly)) {
            QTextStream in{&file};
            while (!in.atEnd()) {
                const auto parts = in.readLine().split(' ');
                if (parts.size() == 4) {
                    seen[parts[0].toStdString()] = {parts[1].toLongLong(), parts[2].toLongLong()};
                    next = parts[3].toLongLong();
                }
            }
            file.close();
        }
        const auto found = [&] {
            const auto it = seen.find(name);
            if (it == seen.end()) {
                return false;
            }
            out = it->second;
            return true;
        };
        if (found()) {
            return true;
        }
        QByteArray add;
        bool done = false;
        // the headers read 64 KB at a time: the empty entries a tar can start with (NSSL's 49 "_ready" files) lie one after another, a request each was 300 ms each
        QByteArray block;
        long long blockStart = -1;
        for (int guard = 0; guard < 400 && !done; guard++) {
            if (blockStart < 0 || next < blockStart || next + 512 > blockStart + block.size()) {
                block = URL::getBytesRange(url, next, next + 65535);
                blockStart = next;
            }
            const auto header = block.mid(static_cast<qsizetype>(next - blockStart), 512);
            if (header.size() < 512 || header[0] == '\0') {
                break;
            }
            const std::string entry{header.constData(), strnlen(header.constData(), 100)};
            const long long size = QByteArray{header.constData() + 124, 12}.trimmed().toLongLong(nullptr, 8);
            if (size < 0 || size > maxMember) {   // a header that is not one (or a tar that is not ours): stop, do not follow it
                break;
            }
            const long long data = next + 512;
            next = data + (size + 511) / 512 * 512;
            // (a name goes into the index file, a line of words: one with a space or a control character would be read back as something else)
            const bool plainName = std::none_of(entry.begin(), entry.end(), [] (unsigned char c) { return c <= 0x20 || c == 0x7f; });
            if (!plainName) {
                continue;
            }
            if (size > 0) {
                const auto slash = entry.rfind('/');
                const auto base = slash == std::string::npos ? entry : entry.substr(slash + 1);
                seen[base] = {data, size};
                add += QByteArray::fromStdString(base) + " " + QByteArray::number(data) + " " + QByteArray::number(size) + " " + QByteArray::number(next) + "\n";
                done = base == name;
            } else {
                add += QByteArray::fromStdString(entry) + " 0 0 " + QByteArray::number(next) + "\n";
            }
        }
        if (!add.isEmpty()) {
            QFile keep{indexPath};
            if (keep.open(QIODevice::Append)) {
                keep.write(add);
            }
        }
        if (!found()) {
            error = "the tar does not have " + name + " (yet)";
            return false;
        }
        return true;
    }
}

namespace {
    // the end of the last whole GRIB message of `plain` (0: none; -1: it does not start with a GRIB message)
    long long wholeMessages(const std::string& plain) {
        size_t at = 0;
        while (at + 16 <= plain.size()) {
            if (plain.compare(at, 4, "GRIB") != 0) {
                return at == 0 ? -1 : static_cast<long long>(at);
            }
            unsigned long long length = 0;
            for (size_t k = 8; k < 16; k++) {
                length = (length << 8) | static_cast<unsigned char>(plain[at + k]);
            }
            if (length < 16 || at + length > plain.size()) {
                break;
            }
            at += length;
        }
        return static_cast<long long>(at);
    }

    bool saveFile(const QString& path, const char * data, qint64 size) {
        QSaveFile save{path};
        return save.open(QIODevice::WriteOnly) && save.write(data, size) == size && save.commit();
    }
}

bool TarReader::extract(const std::string& url, const std::string& name, const QString& indexPath, const QString& path, const std::string& expect, std::string& error,
                        const std::function<bool(const QString& part)>& enough, QString * used) {
    std::lock_guard lock{lockFor(path)};
    if (used != nullptr) {
        *used = path;
    }
    if (QFile::exists(path)) {
        return true;
    }
    const auto missingKey = url + "|" + name;
    {
        const std::lock_guard hold{missingMutex};
        const auto found = missing.find(missingKey);
        if (found != missing.end()) {
            if (std::chrono::steady_clock::now() - found->second.first < missingFor) {
                error = found->second.second;
                return false;
            }
            missing.erase(found);
        }
    }
    Member member;
    if (!findMember(url, indexPath, name, member, error)) {
        const std::lock_guard hold{missingMutex};
        if (missing.size() > 2000) {
            missing.clear();
        }
        missing[missingKey] = {std::chrono::steady_clock::now(), error};
        return false;
    }
    if (member.offset < 0 || member.size <= 0 || member.size > maxMember) {   // (also what an index file kept from before says)
        error = name + " has a size that can not be right";
        return false;
    }
    const bool gz = name.size() > 3 && name.compare(name.size() - 3, 3, ".gz") == 0;
    const auto unpack = [&] (const QByteArray& packed, std::string& plain, bool whole) {   // whole: every byte must unpack; else what a cut off stream gives (all but its last piece)
        plain.clear();
        if (!gz) {
            plain.assign(packed.constData(), static_cast<size_t>(packed.size()));
            return true;
        }
        if (whole) {
            return UtilityGzip::gunzip(std::string{packed.constData(), static_cast<size_t>(packed.size())}, plain);
        }
        UtilityGzip::gunzipStream(std::string{packed.constData(), static_cast<size_t>(packed.size())}, 65536, [&plain] (const char * data, size_t size) {
            plain.append(data, size);
            return true;
        });
        return true;
    };
    const auto finish = [&] (const QByteArray& packed) {   // the whole member: kept for every field of the hour
        std::string plain;
        if (!unpack(packed, plain, true)) {
            error = "could not unpack " + name;
            return false;
        }
        if (!expect.empty() && plain.compare(0, expect.size(), expect) != 0) {
            error = name + " is not what it should be (" + expect + ")";
            return false;
        }
        if (!saveFile(path, plain.data(), static_cast<qint64>(plain.size()))) {
            error = "could not write " + path.toStdString();
            return false;
        }
        return true;
    };
    const QFileInfo target{path};
    const auto removeParts = [&] {
        QFile::remove(path + ".part");
        for (const auto& head : QDir{target.absolutePath()}.entryList({target.fileName() + ".head*"}, QDir::Files)) {
            QFile::remove(target.absolutePath() + "/" + head);
        }
    };
    if (!enough) {
        const auto packed = URL::getBytesRange(url, member.offset, member.offset + member.size - 1);
        if (packed.size() != member.size) {
            error = "could not download " + name;
            return false;
        }
        return finish(packed);
    }
    QByteArray packed;
    if (QFile part{path + ".part"}; part.open(QIODevice::ReadOnly)) {
        packed = part.readAll();
        if (packed.size() > member.size) {
            packed.clear();
        }
    }
    QString lastHead;
    while (true) {
        if (packed.size() == member.size) {
            if (!finish(packed)) {
                return false;
            }
            removeParts();
            return true;
        }
        if (!packed.isEmpty()) {
            std::string plain;
            unpack(packed, plain, false);
            const long long cut = wholeMessages(plain);
            if (cut < 0 || (!expect.empty() && plain.size() >= expect.size() && plain.compare(0, expect.size(), expect) != 0)) {
                error = name + " is not what it should be (" + expect + ")";
                return false;
            }
            if (cut > 0) {
                const QString head = path + ".head" + QString::number(cut) + ".grb2";   // (named by its size: a file another field is reading is never written over)
                if (head != lastHead) {
                    if (!QFile::exists(head) && !saveFile(head, plain.data(), static_cast<qint64>(cut))) {
                        error = "could not write " + head.toStdString();
                        return false;
                    }
                    lastHead = head;
                    for (const auto& older : QDir{target.absolutePath()}.entryList({target.fileName() + ".head*"}, QDir::Files)) {   // (the smaller ones: this one has all they have)
                        if (target.absolutePath() + "/" + older != head) {
                            QFile::remove(target.absolutePath() + "/" + older);
                        }
                    }
                    if (enough(head)) {
                        if (used != nullptr) {
                            *used = head;
                        }
                        return true;
                    }
                }
            }
        }
        const long long have = packed.size();
        const long long next = std::min<long long>(member.size, std::max<long long>(2 * have, 1 << 20));
        const auto more = URL::getBytesRange(url, member.offset + have, member.offset + next - 1);
        if (more.size() != next - have) {
            error = "could not download " + name;
            return false;
        }
        packed += more;
        if (packed.size() < member.size && !saveFile(path + ".part", packed.constData(), packed.size())) {
            error = "could not write " + path.toStdString() + ".part";
            return false;
        }
    }
}
