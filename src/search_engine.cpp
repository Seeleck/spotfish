// SPDX-FileCopyrightText: 2026 Cutefish Spotlight Contributors
// SPDX-License-Identifier: BSD-3-Clause

#include "search_engine.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <deque>
#include <dirent.h>
#include <sys/stat.h>
#include <unordered_set>
#include <utility>

#include "base/application_registry.h"
#include "base/dbus.h"
#include "base/event_loop.h"
#include "base/mime_apps.h"
#include "base/paths.h"
#include "base/process.h"
#include "cutefish/files/file_item.h"
#include "cutefish/files/mime_types.h"
#include "cutefish/files/url.h"

namespace spotlight {

namespace {

uint32_t nextUtf8Codepoint(std::string_view sv, size_t& pos)
{
    unsigned char b0 = static_cast<unsigned char>(sv[pos]);
    if (b0 < 0x80) {
        ++pos;
        return b0;
    }
    if ((b0 & 0xE0) == 0xC0 && pos + 1 < sv.size()) {
        uint32_t cp = ((b0 & 0x1F) << 6) | (static_cast<unsigned char>(sv[pos + 1]) & 0x3F);
        pos += 2;
        return cp;
    }
    if ((b0 & 0xF0) == 0xE0 && pos + 2 < sv.size()) {
        uint32_t cp = ((b0 & 0x0F) << 12) |
                      ((static_cast<unsigned char>(sv[pos + 1]) & 0x3F) << 6) |
                      (static_cast<unsigned char>(sv[pos + 2]) & 0x3F);
        pos += 3;
        return cp;
    }
    if ((b0 & 0xF8) == 0xF0 && pos + 3 < sv.size()) {
        uint32_t cp = ((b0 & 0x07) << 18) |
                      ((static_cast<unsigned char>(sv[pos + 1]) & 0x3F) << 12) |
                      ((static_cast<unsigned char>(sv[pos + 2]) & 0x3F) << 6) |
                      (static_cast<unsigned char>(sv[pos + 3]) & 0x3F);
        pos += 4;
        return cp;
    }
    ++pos;
    return b0;
}

void appendUtf8(std::string& out, uint32_t cp)
{
    if (cp < 0x80) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

uint32_t foldLatinCodepoint(uint32_t cp)
{
    if (cp >= 'A' && cp <= 'Z')
        return cp + ('a' - 'A');
    switch (cp) {
    case 0x00C0: case 0x00C1: case 0x00C2: case 0x00C3: case 0x00C4: case 0x00C5:
    case 0x00E0: case 0x00E1: case 0x00E2: case 0x00E3: case 0x00E4: case 0x00E5:
        return 'a';
    case 0x00C7: case 0x00E7:
        return 'c';
    case 0x00C8: case 0x00C9: case 0x00CA: case 0x00CB:
    case 0x00E8: case 0x00E9: case 0x00EA: case 0x00EB:
        return 'e';
    case 0x00CC: case 0x00CD: case 0x00CE: case 0x00CF:
    case 0x00EC: case 0x00ED: case 0x00EE: case 0x00EF:
        return 'i';
    case 0x00D1: case 0x00F1:
        return 'n';
    case 0x00D2: case 0x00D3: case 0x00D4: case 0x00D5: case 0x00D6: case 0x00D8:
    case 0x00F2: case 0x00F3: case 0x00F4: case 0x00F5: case 0x00F6: case 0x00F8:
        return 'o';
    case 0x00D9: case 0x00DA: case 0x00DB: case 0x00DC:
    case 0x00F9: case 0x00FA: case 0x00FB: case 0x00FC:
        return 'u';
    case 0x00DD: case 0x00FD: case 0x00FF:
        return 'y';
    default:
        return cp;
    }
}

bool isWordBoundaryChar(char c)
{
    return c == ' ' || c == '-' || c == '_' || c == '.' || c == '/' || c == ':';
}

bool containsAtWordBoundary(std::string_view haystack, std::string_view needle)
{
    if (needle.empty())
        return false;
    size_t pos = 0;
    while ((pos = haystack.find(needle, pos)) != std::string_view::npos) {
        if (pos == 0 || isWordBoundaryChar(haystack[pos - 1]))
            return true;
        ++pos;
    }
    return false;
}

bool isSubsequence(std::string_view haystack, std::string_view needle)
{
    if (needle.size() < 2 || needle.size() > haystack.size())
        return false;
    size_t j = 0;
    for (size_t i = 0; i < haystack.size() && j < needle.size(); ++i) {
        if (haystack[i] == needle[j])
            ++j;
    }
    return j == needle.size();
}

bool shouldSkipDirectoryName(std::string_view name)
{
    if (name.empty())
        return true;
    if (name.front() == '.')
        return true;
    return name == "node_modules" || name == "__pycache__" || name == "CMakeFiles" ||
           name == "venv" || name == "dist" || name == "cache";
}

std::string makeDisplayDir(const std::string& parentPath, const std::string& homeDir)
{
    if (parentPath.empty())
        return {};
    if (!homeDir.empty()) {
        if (parentPath == homeDir)
            return "~";
        if (parentPath.size() > homeDir.size() &&
            parentPath.compare(0, homeDir.size(), homeDir) == 0 &&
            parentPath[homeDir.size()] == '/') {
            return "~" + parentPath.substr(homeDir.size());
        }
    }
    return parentPath;
}

struct DevIno
{
    dev_t dev = 0;
    ino_t ino = 0;
    bool operator==(const DevIno&) const = default;
};

struct DevInoHash
{
    size_t operator()(const DevIno& x) const noexcept
    {
        return std::hash<uint64_t>{}(static_cast<uint64_t>(x.dev) * 1315423911ULL ^ static_cast<uint64_t>(x.ino));
    }
};

std::string resolveFileIconName(const IndexedFile& item)
{
    if (item.isDir) {
        std::string stdIcon = cutefish::files::standardFolderIconName(item.path);
        if (!stdIcon.empty())
            return stdIcon;
        return "folder";
    }
    std::string mimeType = cutefish::files::mime::typeForFile(item.path);
    if (!mimeType.empty()) {
        std::string icon = cutefish::files::mime::iconName(mimeType);
        if (!icon.empty())
            return icon;
    }
    return "text-x-generic";
}

} // namespace

std::string foldForSearch(std::string_view utf8)
{
    std::string out;
    out.reserve(utf8.size());
    size_t pos = 0;
    while (pos < utf8.size()) {
        uint32_t cp = nextUtf8Codepoint(utf8, pos);
        appendUtf8(out, foldLatinCodepoint(cp));
    }
    return out;
}

std::vector<std::string> splitSearchWords(std::string_view foldedQuery)
{
    std::vector<std::string> words;
    size_t i = 0;
    while (i < foldedQuery.size()) {
        while (i < foldedQuery.size() && std::isspace(static_cast<unsigned char>(foldedQuery[i])))
            ++i;
        size_t start = i;
        while (i < foldedQuery.size() && !std::isspace(static_cast<unsigned char>(foldedQuery[i])))
            ++i;
        if (i > start)
            words.emplace_back(foldedQuery.substr(start, i - start));
    }
    return words;
}

std::vector<AppResult> searchApplications(
    const std::vector<std::shared_ptr<const cutefish::base::DesktopEntry>>& entries,
    std::string_view query,
    size_t maxResults)
{
    std::string foldedQuery = foldForSearch(query);
    std::vector<std::string> words = splitSearchWords(foldedQuery);
    if (words.empty())
        return {};

    std::string joinedQuery;
    for (size_t i = 0; i < words.size(); ++i) {
        if (i > 0)
            joinedQuery.push_back(' ');
        joinedQuery += words[i];
    }

    std::vector<AppResult> results;
    for (const auto& entry : entries) {
        if (!entry || !entry->shouldShow())
            continue;

        std::string foldedName = foldForSearch(entry->name);
        std::string foldedGeneric = foldForSearch(entry->genericName);
        std::string foldedComment = foldForSearch(entry->comment);
        std::string foldedId = foldForSearch(entry->id);
        std::string foldedKeywords;
        for (const auto& kw : entry->keywords) {
            if (!foldedKeywords.empty())
                foldedKeywords.push_back(' ');
            foldedKeywords += foldForSearch(kw);
        }

        int score = 0;
        bool allWordsMatched = true;
        for (const auto& w : words) {
            int wordScore = 0;
            if (foldedName == w) {
                wordScore = 500;
            } else if (foldedName.rfind(w, 0) == 0) {
                wordScore = 360;
            } else if (containsAtWordBoundary(foldedName, w)) {
                wordScore = 260;
            } else if (foldedName.find(w) != std::string::npos) {
                wordScore = 180;
            } else if (!foldedGeneric.empty() && foldedGeneric.find(w) != std::string::npos) {
                wordScore = 110;
            } else if (!foldedKeywords.empty() && foldedKeywords.find(w) != std::string::npos) {
                wordScore = 100;
            } else if (!foldedId.empty() && foldedId.find(w) != std::string::npos) {
                wordScore = 90;
            } else if (!foldedComment.empty() && foldedComment.find(w) != std::string::npos) {
                wordScore = 60;
            } else if (words.size() == 1 && isSubsequence(foldedName, w)) {
                wordScore = 35;
            }

            if (wordScore == 0) {
                allWordsMatched = false;
                break;
            }
            score += wordScore;
        }

        if (!allWordsMatched)
            continue;

        if (foldedName == joinedQuery)
            score += 600;
        else if (foldedName.rfind(joinedQuery, 0) == 0)
            score += 350;
        else if (containsAtWordBoundary(foldedName, joinedQuery))
            score += 200;

        // Slight preference for concise primary app names on ties.
        score -= static_cast<int>(std::min<size_t>(foldedName.size(), 40)) / 4;

        std::string subtitle = !entry->genericName.empty() ? entry->genericName : entry->comment;
        results.push_back(AppResult{
            entry,
            entry->name,
            std::move(subtitle),
            entry->icon,
            score,
        });
    }

    std::sort(results.begin(), results.end(), [](const AppResult& a, const AppResult& b) {
        if (a.score != b.score)
            return a.score > b.score;
        return a.name < b.name;
    });

    if (results.size() > maxResults)
        results.resize(maxResults);
    return results;
}

std::vector<IndexedFile> indexDirectoryRoots(
    const std::vector<std::string>& roots,
    const std::string& homeDir,
    int maxDepth,
    size_t maxEntries)
{
    std::vector<IndexedFile> out;
    std::unordered_set<DevIno, DevInoHash> visitedDirs;

    struct QueueEntry
    {
        std::string path;
        int depth;
    };
    std::deque<QueueEntry> queue;

    for (const auto& root : roots) {
        if (root.empty())
            continue;
        struct stat st{};
        if (::stat(root.c_str(), &st) != 0 || !S_ISDIR(st.st_mode))
            continue;
        DevIno key{st.st_dev, st.st_ino};
        if (visitedDirs.insert(key).second)
            queue.push_back({root, 0});
    }

    while (!queue.empty() && out.size() < maxEntries) {
        QueueEntry cur = std::move(queue.front());
        queue.pop_front();

        DIR* dir = ::opendir(cur.path.c_str());
        if (!dir)
            continue;

        std::string displayDir = makeDisplayDir(cur.path, homeDir);

        while (struct dirent* ent = ::readdir(dir)) {
            if (out.size() >= maxEntries)
                break;

            const char* dname = ent->d_name;
            if (std::strcmp(dname, ".") == 0 || std::strcmp(dname, "..") == 0)
                continue;

            std::string_view nameView(dname);
            if (shouldSkipDirectoryName(nameView))
                continue;

            std::string fullPath = cur.path;
            if (fullPath.back() != '/')
                fullPath.push_back('/');
            fullPath.append(nameView);

            struct stat st{};
            if (::lstat(fullPath.c_str(), &st) != 0)
                continue;
            if (S_ISLNK(st.st_mode))
                continue;

            bool isDir = S_ISDIR(st.st_mode);
            if (!isDir && !S_ISREG(st.st_mode))
                continue;

            IndexedFile item;
            item.name = std::string(nameView);
            item.foldedName = foldForSearch(item.name);
            item.path = fullPath;
            item.foldedPath = foldForSearch(fullPath);
            item.displayDir = displayDir;
            item.isDir = isDir;
            item.depth = cur.depth + 1;
            item.mtime = static_cast<int64_t>(st.st_mtime);
            out.push_back(std::move(item));

            if (isDir && cur.depth + 1 < maxDepth) {
                DevIno key{st.st_dev, st.st_ino};
                if (visitedDirs.insert(key).second)
                    queue.push_back({std::move(fullPath), cur.depth + 1});
            }
        }
        ::closedir(dir);
    }

    return out;
}

std::vector<FileResult> searchIndexedFiles(
    const std::vector<IndexedFile>& index,
    std::string_view query,
    size_t maxResults,
    bool resolveIcons)
{
    std::string foldedQuery = foldForSearch(query);
    std::vector<std::string> words = splitSearchWords(foldedQuery);
    if (words.empty())
        return {};

    bool includeHidden = (!words.empty() && !words[0].empty() && words[0][0] == '.');
    std::string joinedQuery;
    for (size_t i = 0; i < words.size(); ++i) {
        if (i > 0)
            joinedQuery.push_back(' ');
        joinedQuery += words[i];
    }

    struct ScoredIndex
    {
        size_t idx = 0;
        int score = 0;
    };
    std::vector<ScoredIndex> matches;
    matches.reserve(64);

    for (size_t i = 0; i < index.size(); ++i) {
        const IndexedFile& item = index[i];
        if (!includeHidden && !item.name.empty() && item.name[0] == '.')
            continue;

        int score = 0;
        bool ok = true;
        bool nameMatchedAtLeastOnce = false;

        for (const auto& w : words) {
            int ws = 0;
            if (item.foldedName == w) {
                ws = 500;
                nameMatchedAtLeastOnce = true;
            } else if (item.foldedName.rfind(w, 0) == 0) {
                ws = 360;
                nameMatchedAtLeastOnce = true;
            } else if (containsAtWordBoundary(item.foldedName, w)) {
                ws = 260;
                nameMatchedAtLeastOnce = true;
            } else if (item.foldedName.find(w) != std::string::npos) {
                ws = 170;
                nameMatchedAtLeastOnce = true;
            } else if (item.foldedPath.find(w) != std::string::npos) {
                ws = 55;
            }

            if (ws == 0) {
                ok = false;
                break;
            }
            score += ws;
        }

        if (!ok || !nameMatchedAtLeastOnce)
            continue;

        if (item.foldedName == joinedQuery)
            score += 550;
        else if (item.foldedName.rfind(joinedQuery, 0) == 0)
            score += 300;

        if (item.isDir)
            score += 35;

        // Favor files closer to the top of the user's folders.
        score -= item.depth * 18;
        score -= static_cast<int>(std::min<size_t>(item.name.size(), 48)) / 6;

        matches.push_back({i, score});
    }

    std::sort(matches.begin(), matches.end(), [&](const ScoredIndex& a, const ScoredIndex& b) {
        if (a.score != b.score)
            return a.score > b.score;
        if (index[a.idx].mtime != index[b.idx].mtime)
            return index[a.idx].mtime > index[b.idx].mtime;
        return index[a.idx].name < index[b.idx].name;
    });

    if (matches.size() > maxResults)
        matches.resize(maxResults);

    std::vector<FileResult> results;
    results.reserve(matches.size());
    for (const auto& m : matches) {
        const IndexedFile& item = index[m.idx];
        results.push_back(FileResult{
            item.name,
            item.path,
            item.displayDir,
            resolveIcons ? resolveFileIconName(item) : (item.isDir ? "folder" : "text-x-generic"),
            item.isDir,
            m.score,
        });
    }
    return results;
}

SearchEngine::SearchEngine(cutefish::base::EventLoop& loop, std::vector<std::string> customRoots)
    : m_loop(loop)
    , m_registry(cutefish::base::ApplicationRegistry::instance(&loop))
    , m_customRoots(std::move(customRoots))
{
    m_registryChanged = m_registry.changed.connect([this] {
        indexUpdated.emit();
    });
    refreshFileIndexIfNeeded(true);
}

SearchEngine::~SearchEngine() = default;

void SearchEngine::refreshFileIndexIfNeeded(bool force)
{
    if (m_indexing)
        return;

    auto now = std::chrono::steady_clock::now();
    if (!force && m_lastIndexedAt != std::chrono::steady_clock::time_point{} &&
        (now - m_lastIndexedAt) < std::chrono::seconds(45)) {
        return;
    }

    m_indexing = true;
    std::string home = cutefish::base::paths::home();
    std::vector<std::string> roots;
    if (!m_customRoots.empty()) {
        roots = m_customRoots;
        if (!roots.empty())
            home = roots.front();
    } else {
        auto addUniqueRoot = [&](const std::string& p) {
            if (p.empty())
                return;
            if (std::find(roots.begin(), roots.end(), p) == roots.end())
                roots.push_back(p);
        };

        using UD = cutefish::base::paths::UserDirectory;
        addUniqueRoot(cutefish::base::paths::userDirectory(UD::Desktop));
        addUniqueRoot(cutefish::base::paths::userDirectory(UD::Documents));
        addUniqueRoot(cutefish::base::paths::userDirectory(UD::Downloads));
        addUniqueRoot(cutefish::base::paths::userDirectory(UD::Pictures));
        addUniqueRoot(cutefish::base::paths::userDirectory(UD::Music));
        addUniqueRoot(cutefish::base::paths::userDirectory(UD::Videos));
        addUniqueRoot(home);
    }

    m_indexJob = cutefish::base::runInThread(
        [roots = std::move(roots), home]() {
            return indexDirectoryRoots(roots, home, 6, 50000);
        },
        [this](std::vector<IndexedFile> indexed) {
            m_fileIndex = std::move(indexed);
            m_lastIndexedAt = std::chrono::steady_clock::now();
            m_indexing = false;
            indexUpdated.emit();
        });
}

SearchResults SearchEngine::search(std::string_view query, size_t maxApps, size_t maxFiles) const
{
    SearchResults results;
    results.apps = searchApplications(m_registry.applications(), query, maxApps);
    results.files = searchIndexedFiles(m_fileIndex, query, maxFiles, true);
    return results;
}

bool SearchEngine::launchApp(const cutefish::base::DesktopEntry& entry, const std::string& activationToken)
{
    if (entry.dbusActivatable && !entry.id.empty()) {
        if (auto* bus = cutefish::base::dbus::Connection::session()) {
            cutefish::base::dbus::Proxy proxy(bus, "org.cutefish.AppRuntime", "/AppRuntime",
                                              "org.cutefish.AppRuntime");
            std::vector<std::string> args;
            auto reply = proxy.call("launchApplication", entry.id, args, activationToken);
            if (reply && reply.value<bool>().value_or(false))
                return true;
        }
    }

    std::vector<std::string> cmd = entry.command();
    if (cmd.empty())
        return false;

    std::string program = cmd.front();
    std::vector<std::string> args(cmd.begin() + 1, cmd.end());
    std::vector<std::string> env;
    if (!activationToken.empty())
        env.push_back("XDG_ACTIVATION_TOKEN=" + activationToken);

    pid_t pid = cutefish::base::Process::startDetached(program, args, entry.workingDirectory, env);
    if (pid > 0)
        return true;

    if (!entry.id.empty()) {
        if (auto* bus = cutefish::base::dbus::Connection::session()) {
            cutefish::base::dbus::Proxy proxy(bus, "org.cutefish.AppRuntime", "/AppRuntime",
                                              "org.cutefish.AppRuntime");
            std::vector<std::string> emptyArgs;
            auto reply = proxy.call("launchApplication", entry.id, emptyArgs, activationToken);
            if (reply && reply.value<bool>().value_or(false))
                return true;
        }
    }
    return false;
}

void SearchEngine::openFile(const std::string& path,
                            const std::string& activationToken,
                            std::function<void(bool)> done)
{
    std::string uri = cutefish::files::Url::fromLocalFile(path).toString();
    cutefish::base::mimeapps::openUri(
        uri,
        activationToken,
        [path, activationToken, done = std::move(done)](bool started) {
            if (started) {
                if (done)
                    done(true);
                return;
            }
            std::vector<std::string> env;
            if (!activationToken.empty())
                env.push_back("XDG_ACTIVATION_TOKEN=" + activationToken);
            pid_t pid = cutefish::base::Process::startDetached("xdg-open", {path}, {}, env);
            if (done)
                done(pid > 0);
        });
}

} // namespace spotlight
